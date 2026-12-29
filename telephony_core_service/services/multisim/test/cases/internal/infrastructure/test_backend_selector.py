#!/usr/bin/env python3
import json
import re
import shlex
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parents[3] / 'scripts'
sys.path.insert(0, str(SCRIPTS))
from backend_selector import capability_report, gtest_filter, load_config, resolve
import build_replacement as build
from host_build_contract import (
    REPLACEMENT_CMI, REPLACEMENT_LEGACY, REPLACEMENT_TARGET,
    check_cmi_product_boundary, check_esim_commands, check_graph, legacy_host_sources,
    LEGACY_ARCHIVE, LEGACY_HEADER_USERS, SHARED_LIBRARY, SHARED_TEST,
    TARGET_ARCHIVE, TARGET_LOGICAL_ONLY, TARGET_TEST,
)
from target_sources import check_target_sources, manifest_text, production_sources
from compare_backends import (
    compare, compare_reports, C0, C0_ORACLE, IMS_REPLACEMENT_CONTRACT, PRIMARY_REPLACEMENT_CONTRACTS, load_oracle,
)
from test import backend_filter, build_plan
from check_editor import classify_debug_symbol_output
from _paths import CORE, TEST


class BackendSelectorTest(unittest.TestCase):
    def test_host_lifecycle_tokens_cannot_enter_production_cmi(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'core_manager_inner.cpp'
            header = Path(directory) / 'core_manager_inner.h'
            source.write_text('int Query() { return 0; }\n')
            header.write_text('class CoreManagerInner {};\n')
            check_cmi_product_boundary(source, header)
            source.write_text('void PublishSimManagerForHost();\n')
            with self.assertRaisesRegex(ValueError, 'Host-only CMI lifecycle token'):
                check_cmi_product_boundary(source, header)

    def test_both_unfiltered_plan_keeps_existing_legacy_and_target_elfs(self):
        args = SimpleNamespace(backend='both', target=None, action='run', build_if_missing=False,
                               platform='host', filter='*')
        targets, routing = build_plan(args, False)
        self.assertEqual(targets, build.LEGACY + ['sim_test_target_host', build.REPLACEMENT_TEST])
        self.assertEqual(routing, [])

    def test_exact_target_reuse_selects_only_the_registered_elf(self):
        args = SimpleNamespace(backend='target', target=None, action='run', build_if_missing=False,
                               platform='host', filter='AF2Module.FactoryPublishesRealTopologyAndRunsC0')
        self.assertEqual(build_plan(args, False), (['sim_test_target_host'], []))
        args.filter = 'SimServiceSharedTestFixture.TwoCardDiscoveryAndRoleAssignment'
        self.assertEqual(build_plan(args, False), ([build.SHARED_TEST], []))

    def test_approved_compatibility_has_independent_regression_contracts(self):
        matrix = json.loads((TEST / 'config/approved_compatibility_contracts.json').read_text())
        contracts = matrix['contracts']
        milestones = {'CD-01': 'M6', 'CD-02': 'M7A', 'CD-03': 'M7B', 'CD-04': 'M9'}
        self.assertEqual({key: row['milestone'] for key, row in contracts.items()}, milestones)
        record = CORE / matrix['decision_record']
        decisions = record.read_text()
        state = (CORE / 'docs/SIM_Refactor_Execution_State.md').read_text()
        scenarios = json.loads((TEST / 'config/backend_capabilities.json').read_text())['scenarios']
        common = {row['id']: row for row in scenarios if row['differential'] == 'SUPPORTED'}
        common_target_cases = {row['target']['test'] for row in common.values()}
        from test_flow_catalog import load_flows
        target = load_flows()
        legacy = (TEST / 'cases/internal/primary_initialization_test.cpp').read_text()

        def assert_registered(source, test_name):
            suite, case = test_name.split('.')
            self.assertRegex(source, rf'\bTEST(?:_F)?\(\s*{re.escape(suite)},\s*{re.escape(case)}\s*\)')

        for key, row in contracts.items():
            with self.subTest(decision=key):
                anchor = key.lower()
                self.assertIn(f'<a id="{anchor}"></a>', decisions)
                self.assertIn(f'{record.name}#{anchor}', state)
                self.assertEqual(row['status'], 'APPROVED_TARGET_BEHAVIOR')
                if 'shared_control' in row:
                    self.assertNotIn('common_scenario', row)
                    assert_registered(legacy, row['shared_control']['legacy'])
                    self.assertIn(row['shared_control']['target'], target)
                else:
                    self.assertIn(row['common_scenario'], common)
                self.assertTrue(row['target_host'])
                for case in row['target_host']:
                    self.assertIn(case, target)
                    self.assertNotIn(case, common_target_cases)
                if 'legacy_host' in row:
                    self.assertEqual(row['legacy_host']['init_model'], 'single-active')
                    assert_registered(legacy, row['legacy_host']['case'])
                else:
                    self.assertTrue((CORE / row['legacy_source_only']).is_file())
                for host in row.get('legacy_additional_host', []):
                    self.assertEqual(host['init_model'], 'dual-active-primary0')
                    assert_registered(legacy, host['case'])

    def test_unfiltered_both_run_uses_reviewed_differential_cases(self):
        args = SimpleNamespace(action='run', backend='both', filter='*', platform='host')
        legacy = backend_filter(args, 'legacy').split(':')
        target = backend_filter(args, 'target').split(':')
        self.assertIn('RealSimPrimary.C0CoreToRealManagerAndController', legacy)
        self.assertIn('TargetPrimary.C0AssignmentServiceAlreadyPrimary', target)
        self.assertNotIn('TargetArchitecture.C0PrimaryPlanUsesNoDeviceSwitch', target)
        self.assertEqual(len(legacy), len(target))
        args.action = 'all'
        self.assertEqual(backend_filter(args, 'legacy'), '*')

    def test_host_route_uses_current_registrations_and_gn_ownership(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            cases = root / 'cases'
            cases.mkdir()
            legacy, target = cases/'legacy.cpp', cases/'target.cpp'
            legacy.write_text('TEST_F(Fixture, First) {}\nTEST_P(Param, Values) {}')
            target.write_text('TEST_F(Fixture, Second) {}')
            targets = [build.LEGACY[0], build.TARGET[0]]
            database = root/'compile_commands.json'
            database.write_text(json.dumps([
                {'directory': str(root), 'file': str(source),
                 'command': f'clang++ -c {source} -o obj/{owner}.{source.stem}.o'}
                for source, owner in zip((legacy, target), targets)
            ]))
            with patch.object(build, 'TEST', root):
                def route(pattern):
                    return build.route_cases(database, [{'targets': targets, 'filter': pattern}])
                self.assertEqual(route('Fixture.Second'), [targets[1]])
                self.assertEqual(route('Prefix/Param.Values/0'), [targets[0]])
                self.assertEqual(route('Fixture.First:Fixture.Second'), targets)
                self.assertEqual(route('Unknown.Case'), targets)
                target.write_text('TEST_F(Fixture, First) {}')
                self.assertEqual(route('Fixture.First'), targets)

    def test_dependency_fast_path_revalidates_changes_and_full_mode(self):
        with tempfile.TemporaryDirectory() as temporary:
            file = Path(temporary) / 'pinned.h'
            file.write_text('correct')
            current, timing = {}, {}
            with patch.object(build, 'digest_file', wraps=build.digest_file) as digest:
                def verify(previous, full=False):
                    build.verify_group('test', [file], lambda: build.digest_file(file),
                                       previous, current, timing, full)
                verify({})
                verify(dict(current))
                self.assertTrue(timing['test']['reused'])
                self.assertEqual(digest.call_count, 1)
                verify(dict(current), full=True)
                self.assertFalse(timing['test']['reused'])
                file.write_text('changed')
                verify(dict(current))
                self.assertFalse(timing['test']['reused'])
                self.assertEqual(digest.call_count, 3)

    def test_defaults_are_legacy_and_host(self):
        config = load_config()
        self.assertEqual(config['backend'], 'legacy')
        self.assertEqual(config['platform'], 'host')

    def test_cli_wins_over_config(self):
        args = SimpleNamespace(backend='target', platform='host', build_if_missing=False,
            compare_with_oracle=False, output_dir=Path('isolated'))
        config = resolve(args)
        self.assertEqual(config['backend'], 'target')
        self.assertFalse(config['build_if_missing'])
        self.assertEqual(config['output_dir'], 'isolated')

    def test_oracle_is_derived_from_frozen_primary_contract(self):
        oracle = load_oracle(C0)
        self.assertEqual(oracle['parameters']['primary_iccid'], C0_ORACLE['parameters']['primary_iccid'])
        self.assertEqual(oracle['notifications'], ['primary', 'data'])
        self.assertEqual(oracle['device_switch_commands'], 0)
        success = load_oracle('SIM028-LEGACY-B-SUCCESS-DUAL-PRIMARY0')
        error = load_oracle('SIM028-LEGACY-B-ERROR-DUAL-PRIMARY0')
        timeout = load_oracle('SIM028-LEGACY-B-TIMEOUT-DUAL-PRIMARY0')
        self.assertEqual(success['device_switch_commands'], 1)
        self.assertEqual(success['retry_count'], 0)
        self.assertEqual(error['api_result'], 83886087)
        self.assertEqual(timeout['api_result'], 83886087)

    def test_independent_data_requires_actual_subscription_and_ordered_trace(self):
        from compare_backends import DATA_CONTRACT

        scenario = DATA_CONTRACT['id']
        def report(subscription, announced, swap=False):
            observation = {
                'public': {'primary': '0', 'data': '1', 'subscription': str(subscription)},
                'parameters': {'persist.telephony.MainSlotId': '0', 'persist.telephony.MainCellularDataSlotId': '1'},
                'events': [
                    {'kind': 'parameter_write', 'fields': {
                        'key': 'persist.telephony.MainCellularDataSlotId', 'value': '1'}},
                    {'kind': 'publication', 'fields': {
                        'action': 'usual.event.SIM.DEFAULT_DATA_SUBSCRIPTION_CHANGED', 'sim': str(announced)}},
                    {'kind': 'diagnostic', 'fields': {'name': 'SET_DEFAULT_CELLULAR_DATA'}},
                    {'kind': 'diagnostic', 'fields': {'name': 'ACCOUNT_NOTIFY'}},
                    {'kind': 'api_return', 'fields': {'result': '0'}},
                ],
            }
            if swap:
                observation['events'][2], observation['events'][3] = observation['events'][3], observation['events'][2]
            return {'status': 'PASS', 'cases': [{'scenario': scenario, 'status': 'PASS',
                     'details': {'properties': {'default_data_observation': json.dumps(observation)}}}]}

        legacy = report(1, 1)
        self.assertEqual(compare_reports(legacy, report(41, 41), [scenario])['overall'], 'PASS')
        self.assertEqual(compare_reports(legacy, report(41, 40), [scenario])['oracle'], 'FAIL')
        self.assertEqual(compare_reports(legacy, report(41, 41, swap=True), [scenario])['oracle'], 'FAIL')
        missing = {'status': 'PASS', 'cases': [{'scenario': scenario, 'status': 'PASS'}]}
        self.assertEqual(compare_reports(legacy, missing, [scenario], False)['overall'], 'BLOCKED')

    def test_empty_slot_oracle_accepts_only_the_two_original_publication_envelopes(self):
        scenario = 'SIM-CMI-DATA-EMPTY-SLOT'
        legacy = load_oracle(scenario, 'legacy')['trace']
        target = load_oracle(scenario, 'target')['trace']

        def report(trace):
            return {'status': 'PASS', 'cases': [{'scenario': scenario, 'status': 'PASS',
                     'details': {'properties': {'placeholder_role_observation': json.dumps({'trace': trace})}}}]}

        outcome = compare_reports(report(legacy), report(target), [scenario])
        self.assertEqual(outcome['overall'], 'PASS')
        self.assertEqual(len(outcome['approved_differences'][0]['legacy_only']), 2)
        self.assertEqual(compare_reports(report(target), report(target), [scenario])['oracle'], 'FAIL')
        self.assertEqual(compare_reports(report(legacy), report(legacy), [scenario])['oracle'], 'FAIL')
        forged = [event.replace(':41', ':1') if event.startswith('broadcast:') else event for event in target]
        self.assertEqual(compare_reports(report(legacy), report(forged), [scenario])['overall'], 'FAIL')

    def test_same_scenario_maps_different_gtest_names(self):
        rows = capability_report('target', 'host', 'C0CoreToRealManagerAndController')
        self.assertEqual(rows[0]['status'], 'SUPPORTED')
        self.assertEqual(rows[0]['scenario'], C0)
        self.assertEqual(gtest_filter('target', rows[0]['scenario']),
            'TargetPrimary.C0AssignmentServiceAlreadyPrimary')

    def test_rejects_invalid_backend(self):
        with tempfile.TemporaryDirectory() as temporary:
            config = Path(temporary) / 'config.json'
            config.write_text(json.dumps({'backend': 'automatic'}))
            with self.assertRaises(ValueError):
                load_config(config)

    def test_comparator_compares_normalized_fields_only(self):
        legacy = [{'scenario': 'S', 'status': 'PASS', 'primary_role': 'B', 'address': 1}]
        target = [{'scenario': 'S', 'status': 'PASS', 'primary_role': 'B', 'address': 2}]
        scenarios, differences = compare(legacy, target)
        self.assertEqual(scenarios, ['S'])
        self.assertEqual(differences, [])

    @staticmethod
    def _report(backend_fields=None):
        fields = dict(C0_ORACLE)
        fields.update(backend_fields or {})
        return {'status': 'PASS', 'cases': [{'scenario': C0, 'status': 'PASS',
            'details': {'properties': {'primary_observation': json.dumps(fields)}}}]}

    def test_both_rejects_zero_matches(self):
        result = compare_reports({'status': 'PASS', 'cases': []},
            {'status': 'PASS', 'cases': []}, [C0])
        self.assertEqual(result['overall'], 'BLOCKED')
        self.assertEqual(result['scenarios'], [C0])

    def test_both_rejects_single_backend_blocked(self):
        result = compare_reports(self._report(), {'status': 'BLOCKED', 'cases': []}, [C0])
        self.assertEqual(result['overall'], 'BLOCKED')
        self.assertEqual(result['legacy_target'], 'BLOCKED')

    def test_both_reports_result_difference(self):
        result = compare_reports(self._report(), self._report({'primary_role': 0}), [C0])
        self.assertEqual(result['overall'], 'FAIL')
        self.assertEqual(result['legacy_target'], 'FAIL')

    def test_both_accepts_same_executed_scenario(self):
        result = compare_reports(self._report(), self._report(), [C0])
        self.assertEqual(result['scenarios'], [C0])
        self.assertEqual(result['oracle'], 'PASS')
        self.assertEqual(result['legacy_target'], 'PASS')
        self.assertEqual(result['overall'], 'PASS')

    def test_both_rejects_missing_or_fabricated_business_fields(self):
        incomplete = self._report()
        observation = json.loads(incomplete['cases'][0]['details']['properties']['primary_observation'])
        observation.pop('primary_role')
        incomplete['cases'][0]['details']['properties']['primary_observation'] = json.dumps(observation)
        result = compare_reports(self._report(), incomplete, [C0])
        self.assertEqual(result['overall'], 'FAIL')
        self.assertEqual(result['oracle'], 'FAIL')
        fabricated_top_level = {'status': 'PASS', 'cases': [{
            'scenario': C0, 'status': 'PASS', **C0_ORACLE}]}
        result = compare_reports(self._report(), fabricated_top_level, [C0])
        self.assertEqual(result['overall'], 'FAIL')
        fabricated = self._report()
        fabricated['cases'][0]['status'] = 'BLOCKED'
        result = compare_reports(fabricated, self._report(), [C0])
        self.assertEqual(result['overall'], 'FAIL')

    def test_architecture_only_cannot_make_both_pass(self):
        result = compare_reports(
            {'status': 'PASS', 'cases': [{'scenario': 'ARCH', 'status': 'PASS'}]},
            {'status': 'PASS', 'cases': [{'scenario': 'ARCH', 'status': 'PASS'}]}, [C0])
        self.assertEqual(result['overall'], 'BLOCKED')

    def test_host_archive_replaces_removed_inputs(self):
        toolchain = (TEST / 'framework/internal/host/gn/BUILD.gn').read_text()
        archive = toolchain.split('tool("alink") {', 1)[1]
        command = re.search(r'^    command = "([^"]+)"$', archive, re.M).group(1)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            output = root / 'libarchive.a'
            first, second = root / 'first.o', root / 'second.o'
            first.write_text('first')
            second.write_text('second')
            for member in (first, second):
                invocation = command.replace('{{output}}', shlex.quote(str(output)))
                invocation = invocation.replace('{{inputs}}', shlex.quote(str(member)))
                subprocess.run(['sh', '-c', invocation], check=True)
            members = subprocess.check_output(['ar', 't', str(output)], text=True).splitlines()
            self.assertEqual(members, ['second.o'])

    def test_target_link_target_has_no_legacy_production(self):
        build = (SCRIPTS.parent / 'framework/internal/host/BUILD.gn').read_text()
        start = build.index('static_library("sim_target_production_host")')
        end = build.index('# Primary-slot entry contract.', start)
        target = build[start:end]
        sources = (CORE / 'sim_target_sources.gni').read_text()
        self.assertIn('sources = sim_target_core_sources', target)
        self.assertIn('role_assignment/primary/primary_switch_plan.cpp', sources)
        self.assertIn('role_assignment/assignment_store_adapter.cpp', sources)
        self.assertNotIn('services/sim/', sources)
        for source in re.findall(r'\$sim_target_root/([^"]+\.cpp)', sources):
            self.assertTrue((CORE / 'services/multisim' / source).is_file(), source)
        self.assertNotIn('services/sim', target)
        self.assertNotIn('sim_production_host', target)

    def test_target_production_manifest_discovers_added_and_removed_cpp(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            manifest = root / 'target.gni'
            first = root / 'account/first.cpp'
            ignored = root / 'test/test_only.cpp'
            for path in [first, ignored, *(root / source for source in TARGET_LOGICAL_ONLY)]:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()

            with self.assertRaisesRegex(ValueError, 'Stale SIM production source list'):
                check_target_sources(root, manifest)
            manifest.write_text(manifest_text(production_sources(root)))
            self.assertEqual(check_target_sources(root, manifest), ['account/first.cpp'])
            before = manifest.stat().st_mtime_ns
            self.assertEqual(check_target_sources(root, manifest), ['account/first.cpp'])
            self.assertEqual(manifest.stat().st_mtime_ns, before)

            second = root / 'card/runtime/second.cpp'
            second.touch()
            with self.assertRaisesRegex(ValueError, 'Stale SIM production source list'):
                check_target_sources(root, manifest)
            manifest.write_text(manifest_text(production_sources(root)))
            self.assertEqual(check_target_sources(root, manifest), ['account/first.cpp', 'card/runtime/second.cpp'])
            first.unlink()
            with self.assertRaisesRegex(ValueError, 'Stale SIM production source list'):
                check_target_sources(root, manifest)
            manifest.write_text(manifest_text(production_sources(root)))
            self.assertEqual(check_target_sources(root, manifest), ['card/runtime/second.cpp'])

    def test_case_source_inventory_tracks_membership_not_ordinary_content(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            ordinary = root / 'ordinary.cpp'
            ordinary.write_text('primary')
            nested = root / 'target/nested.cpp'
            nested.parent.mkdir()
            nested.write_text('test')

            before = build.case_source_inventory(root)
            nested.write_text('changed implementation')
            self.assertEqual(build.case_source_inventory(root), before)
            ordinary.write_text('changed classifier')
            self.assertNotEqual(build.case_source_inventory(root), before)
            renamed = nested.with_name('renamed.cpp')
            nested.rename(renamed)
            self.assertIn('target/renamed.cpp',
                          build.case_source_inventory(root)['members'])

    def test_clangd_database_excludes_g2a_reference_only(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / 'build/compile_commands.json'
            source.parent.mkdir()
            production = '/repo/telephony_core_service/services/core/src/core_service_sim.cpp'
            reference = ('/repo/telephony_core_service/services/multisim/test/'
                         'framework/internal/host/g2a_reference/core_service_sim.cpp')
            source.write_text(json.dumps([
                {'directory': '/repo', 'file': production, 'command': 'clang++ production'},
                {'directory': '/repo', 'file': reference, 'command': 'clang++ reference'},
            ]))
            destination = root / 'clangd/compile_commands.json'
            first = build.update_clangd_database(source, destination)
            retained = json.loads(destination.read_text())
            self.assertEqual([row['file'] for row in retained], [production])
            self.assertEqual(first['commands'], 1)
            self.assertEqual(first['excluded_reference_sources'], 1)
            self.assertTrue(first['changed'])
            reused = build.update_clangd_database(source, destination)
            self.assertFalse(reused['changed'])
            self.assertTrue(reused['reused'])

    def test_debug_symbol_provenance_rejects_other_checkout_and_unrelated_line(self):
        symbol = 'OHOS::Telephony::CoreServiceSim::SetPrimarySlotId(int)'
        source = 'telephony_core_service/services/core/src/core_service_sim.cpp'
        actual = (CORE / 'services/core/src/core_service_sim.cpp').resolve()
        lookup = f'CompileUnit: id = {{0x1}}, file = "{actual}", language = "c++14"'
        breakpoint = f'Breakpoint 1: where = test`{symbol} + 1 at core_service_sim.cpp:519'
        self.assertEqual(
            classify_debug_symbol_output(symbol, source, 518, 0, lookup, 0, breakpoint)['status'],
            'PASS')
        other_checkout = lookup.replace(str(actual), '/other/checkout/' + source)
        self.assertEqual(
            classify_debug_symbol_output(symbol, source, 518, 0, other_checkout, 0, breakpoint)['status'],
            'FAIL')
        unrelated = breakpoint.replace(symbol, 'Unrelated::Function()')
        self.assertEqual(
            classify_debug_symbol_output(symbol, source, 518, 0, lookup, 0, unrelated)['status'],
            'FAIL')

    def test_ims_replacement_rejects_unapproved_query_differences(self):
        contract = IMS_REPLACEMENT_CONTRACT
        scenario = contract['id']

        def report(backend):
            observed = dict(contract['expect'], unbound=contract['CD-02'][backend])
            return {'status': 'PASS', 'cases': [{'status': 'PASS', 'scenario': scenario, 'details': {
                'properties': {'ims_replacement_observation': json.dumps(observed)}}}]}

        legacy = report('legacy')
        target = report('target')
        self.assertEqual(compare_reports(legacy, target, [scenario])['overall'], 'PASS')
        for field, row, column, value in (
            ('common', 1, 2, -1), ('common', 1, 3, 44), ('common', 1, 4, 0),
            ('unbound', None, 0, 1), ('unbound', None, 4, 1),
        ):
            changed = report('target')
            properties = changed['cases'][0]['details']['properties']
            observed = json.loads(properties['ims_replacement_observation'])
            selected = observed[field] if row is None else observed[field][row]
            selected[column] = value
            properties['ims_replacement_observation'] = json.dumps(observed)
            with self.subTest(field=field, row=row, column=column):
                self.assertEqual(compare_reports(legacy, changed, [scenario])['overall'], 'FAIL')

    def test_primary_oracle_rejects_missing_duplicate_and_reordered_effects(self):
        scenario = 'SIM-CORE-PRIMARY-DEDICATED-RADIO'
        original = PRIMARY_REPLACEMENT_CONTRACTS[scenario]['expect']['trace']

        def report(trace):
            return {'status': 'PASS', 'cases': [{'status': 'PASS', 'scenario': scenario, 'details': {
                'properties': {'primary_replacement_observation': json.dumps({'trace': trace})}}}]}

        legacy = report(original)
        self.assertEqual(compare_reports(legacy, report(original), [scenario])['overall'], 'PASS')
        for prefix in ('parameter:persist.telephony.userPreferPrimarySlot=', 'radio:', 'reply:',
                       'parameter:persist.telephony.MainCard.Iccid=', 'main:', 'ACCOUNT_NOTIFY'):
            position = next(i for i, event in enumerate(original) if event.startswith(prefix))
            missing = original[:position] + original[position + 1:]
            repeated = original[:position] + original[position:position + 1] + original[position:]
            reordered = original.copy()
            reordered[position:position + 2] = reversed(reordered[position:position + 2])
            for changed in (missing, repeated, reordered):
                with self.subTest(event=prefix, trace=changed):
                    self.assertEqual(compare_reports(legacy, report(changed), [scenario])['overall'], 'FAIL')
        wrong_flag = [event.replace('phase:0:1', 'phase:0:0') for event in original]
        wrong_radio_slot = [event.replace('radio:1', 'radio:0') for event in original]
        for changed in (wrong_flag, wrong_radio_slot):
            self.assertEqual(compare_reports(legacy, report(changed), [scenario])['overall'], 'FAIL')

    def test_esim_commands_distinguish_the_same_source_in_both_backends(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            database = root / 'compile_commands.json'
            adapter = root / 'gen/legacy_esim'
            adapter.mkdir(parents=True)
            (adapter / 'esim_service.h').touch()
            source = root / 'shared.cpp'
            graph = {label: {'type': 'executable', 'sources': [str(source)]}
                     for label in (REPLACEMENT_LEGACY, REPLACEMENT_TARGET)}

            def check(legacy_flags, target_flags=''):
                rows = []
                for label, flags in ((REPLACEMENT_LEGACY, legacy_flags), (REPLACEMENT_TARGET, target_flags)):
                    output = label.removeprefix('//:') + '.shared.o'
                    rows.append({'directory': str(root), 'file': source.name,
                                 'command': f'clang++ {flags} -c shared.cpp -o obj/{output}'})
                database.write_text(json.dumps(rows))
                check_esim_commands(database, graph)

            original = shlex.quote(str(CORE / 'utils/common/include'))
            macro = '-D CORE_SERVICE_SUPPORT_ESIM=1'
            valid = f'{macro} -I gen/legacy_esim -I{original}'
            check(valid)
            with self.assertRaisesRegex(ValueError, 'esim_service.h'):
                check(f'{macro} -iquote gen/legacy_esim -I{original}')
            with self.assertRaisesRegex(ValueError, 'esim_service.h'):
                check(f'{macro} -I{original} -Igen/legacy_esim')
            with self.assertRaisesRegex(ValueError, 'CORE_SERVICE_SUPPORT_ESIM'):
                check(valid + ' -U CORE_SERVICE_SUPPORT_ESIM')
            with self.assertRaisesRegex(ValueError, 'must not inherit'):
                check(valid, '-DCORE_SERVICE_SUPPORT_ESIM')
            with self.assertRaisesRegex(ValueError, 'esim_service.h'):
                check(valid, '-Igen/legacy_esim')

    def test_host_graph_detects_missing_sources_and_contaminated_links(self):
        legacy = 'sim_manager.cpp'
        self.assertLessEqual({'//:' + name for name in build.LEGACY}, LEGACY_HEADER_USERS)
        self.assertTrue(LEGACY_HEADER_USERS.isdisjoint({'//:' + name for name in build.TARGET}))
        legacy_sources = legacy_host_sources()
        esim_sources = {'esim_controller.cpp', 'esim_file.cpp', 'start_osu_result_callback.cpp'}
        self.assertTrue({legacy, 'esim_manager.cpp'} | esim_sources <= legacy_sources)
        legacy_paths = {CORE / 'services/sim/src' / source for source in legacy_sources}
        target = 'account/account_registry.cpp'
        case = 'cases/target/shared_test.cpp'
        replacement = 'cases/target/replacement/query.cpp'

        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        build_dir = Path(temporary.name)
        adapter = str(build_dir / 'gen/legacy_esim')
        Path(adapter).mkdir(parents=True)
        (Path(adapter) / 'esim_service.h').touch()
        original = str(CORE / 'utils/common/include')

        def node(kind, sources=(), deps=(), testonly=False, *, esim=False):
            return {'type': kind, 'sources': list(map(str, sources)),
                    'deps': list(deps), 'testonly': testonly,
                    'include_dirs': [adapter, original] if esim else [],
                    'defines': ['CORE_SERVICE_SUPPORT_ESIM'] if esim else []}

        def fixture():
            return {
                LEGACY_ARCHIVE: dict(node('static_library', legacy_paths, esim=True),
                                     outputs=[str(build_dir / 'obj/liblibsim_legacy_production_host.a')]),
                TARGET_ARCHIVE: node('static_library', [CORE / 'services/multisim' / target]),
                TARGET_TEST: node('executable', [TEST / case], [TARGET_ARCHIVE], True),
                SHARED_LIBRARY: node('shared_library', [CORE / 'services/multisim' / target]),
                SHARED_TEST: node('executable', deps=[SHARED_LIBRARY, '//:test_entry'], testonly=True),
                REPLACEMENT_CMI: node('source_set', [CORE / 'frameworks/native/src/core_manager_inner.cpp']),
                '//:replacement_core_consumer': node('source_set',
                    [CORE / 'services/core/src/core_service_sim.cpp']),
                '//:scheduler_boundaries': node('source_set'),
                REPLACEMENT_LEGACY: node('executable', [TEST / replacement], [REPLACEMENT_CMI, LEGACY_ARCHIVE],
                                         esim=True),
                REPLACEMENT_TARGET: node('executable', [TEST / replacement,
                    TEST / 'cases/internal/replacement/core_manager_inner_host_lifecycle.cpp',
                    TEST / 'cases/internal/replacement/sim_replacement_host_lifecycle.cpp',
                    TEST / 'cases/internal/replacement/target_ims_replacement_host.cpp',
                    '//primary/security_boundary.cpp'],
                                         [REPLACEMENT_CMI, SHARED_LIBRARY, '//:replacement_core_consumer',
                                          '//:scheduler_boundaries', '//:test_entry']),
                '//:test_entry': node('source_set', deps=['//:googlemock'], testonly=True),
                '//:googlemock': node('static_library', deps=['//:googletest'], testonly=True),
                '//:googletest': node('static_library', testonly=True),
                '//:primary_slot_entry_production': node('source_set', esim=True),
                '//:bootstrap_launcher': node('source_set', esim=True),
                '//:sim_primary_slot_real_test': node('executable',
                    deps=[LEGACY_ARCHIVE, '//:primary_slot_entry_production'], testonly=True, esim=True),
                '//:sim_bootstrap_characterization': node('executable',
                    deps=[LEGACY_ARCHIVE, '//:bootstrap_launcher'], testonly=True, esim=True),
            }

        def run(data, logical=None):
            check_graph(data, legacy_sources, {target},
                        logical or (set(TARGET_LOGICAL_ONLY) | {target}), {case, replacement})

        run(fixture())
        for source in esim_sources:
            with self.subTest(missing=source):
                graph = fixture()
                graph[LEGACY_ARCHIVE]['sources'].remove(str(CORE / 'services/sim/src' / source))
                with self.assertRaisesRegex(ValueError, source):
                    run(graph)
        for label, field, change, message in (
            (LEGACY_ARCHIVE, 'defines', [], 'CORE_SERVICE_SUPPORT_ESIM'),
            (LEGACY_ARCHIVE, 'cflags_cc', ['-UCORE_SERVICE_SUPPORT_ESIM'], 'CORE_SERVICE_SUPPORT_ESIM'),
            ('//:sim_primary_slot_real_test', 'defines', [], 'CORE_SERVICE_SUPPORT_ESIM'),
            ('//:primary_slot_entry_production', 'defines', [], 'CORE_SERVICE_SUPPORT_ESIM'),
            ('//:bootstrap_launcher', 'defines', [], 'CORE_SERVICE_SUPPORT_ESIM'),
            (REPLACEMENT_LEGACY, 'cflags', ['-U', 'CORE_SERVICE_SUPPORT_ESIM'], 'CORE_SERVICE_SUPPORT_ESIM'),
            ('//:sim_primary_slot_real_test', 'include_dirs', [original], 'esim_service.h'),
            (LEGACY_ARCHIVE, 'include_dirs', [original, adapter], 'esim_service.h'),
            ('//:bootstrap_launcher', 'include_dirs', ['/other/gen/legacy_esim', original], 'esim_service.h'),
            (REPLACEMENT_LEGACY, 'cflags_cc', ['-iquote', original], 'esim_service.h'),
            (TARGET_ARCHIVE, 'defines', ['CORE_SERVICE_SUPPORT_ESIM'], 'must not inherit'),
            (TARGET_ARCHIVE, 'defines', ['CORE_SERVICE_SUPPORT_ESIM=1'], 'must not inherit'),
            (TARGET_TEST, 'cflags', ['-DCORE_SERVICE_SUPPORT_ESIM'], 'must not inherit'),
            (SHARED_LIBRARY, 'cflags_cc', ['-DCORE_SERVICE_SUPPORT_ESIM=1'], 'must not inherit'),
            (SHARED_TEST, 'cflags', ['-D', 'CORE_SERVICE_SUPPORT_ESIM=0'], 'must not inherit'),
            (REPLACEMENT_TARGET, 'include_dirs', [adapter, original], 'esim_service.h'),
            (TARGET_TEST, 'cflags_cc', ['-Igen/legacy_esim'], 'esim_service.h'),
            (TARGET_ARCHIVE, 'sources', [], 'account_registry.cpp'),
            (LEGACY_ARCHIVE, 'deps', [TARGET_TEST], 'depends on a test target'),
            (TARGET_TEST, 'deps', [TARGET_ARCHIVE, LEGACY_ARCHIVE], 'no Legacy SIM'),
            (TARGET_TEST, 'sources', [], 'Target case source discovery'),
            (TARGET_TEST, 'sources', [TEST / case, '//stubs/absent_product_functions.cpp'], 'Host lacks'),
            (SHARED_LIBRARY, 'sources', [], 'Host SIM shared library sources'),
            (SHARED_LIBRARY, 'sources', [CORE / 'services/multisim' / target, TEST / case],
             'Host SIM shared library sources'),
            (SHARED_TEST, 'deps', [SHARED_LIBRARY, TARGET_ARCHIVE], 'unapproved target'),
            (REPLACEMENT_CMI, 'sources', [TEST / 'g2a_reference/core_manager_inner.cpp'], 'Replacement CMI source'),
            (REPLACEMENT_TARGET, 'deps', [REPLACEMENT_CMI, SHARED_LIBRARY, TARGET_ARCHIVE, '//:test_entry'],
             'replacement dependency closure'),
            (REPLACEMENT_TARGET, 'deps', [REPLACEMENT_CMI, '//:test_entry'], 'replacement dependency closure'),
            (REPLACEMENT_TARGET, 'deps', [REPLACEMENT_CMI, SHARED_LIBRARY, LEGACY_ARCHIVE, '//:test_entry'],
             'replacement dependency closure'),
            (REPLACEMENT_TARGET, 'sources', [TEST / replacement,
                TEST / 'cases/internal/replacement/core_manager_inner_host_lifecycle.cpp',
                TEST / 'cases/internal/replacement/sim_replacement_host_lifecycle.cpp',
                TEST / 'cases/internal/replacement/target_ims_replacement_host.cpp',
                CORE / 'services/sim/src' / legacy], 'Target replacement executable sources'),
        ):
            with self.subTest(label=label, field=field):
                graph = fixture()
                graph[label][field] = change
                with self.assertRaisesRegex(ValueError, message):
                    run(graph)
                run(fixture())
        with self.assertRaisesRegex(ValueError, 'logical-only CPP disposition'):
            run(fixture(), set(TARGET_LOGICAL_ONLY) | {target, 'card/records/unbuilt.cpp'})


if __name__ == '__main__':
    unittest.main()
