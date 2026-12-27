#!/usr/bin/env python3
"""Counterexamples for the behavior comparison, evidence register, diagnosis and defect proofs."""
import copy
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

TEST = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(TEST / 'scripts'))
import backend_selector  # noqa: E402
import behavior_diagnosis as diagnosis  # noqa: E402
import behavior_trace as trace_source  # noqa: E402
import behavior_evidence as evidence  # noqa: E402
import behavior_guardrail as guardrail  # noqa: E402
from backend_selector import capabilities  # noqa: E402
from behavior_trace import approved_decisions, compare_traces, load_trace, oracle_mismatches  # noqa: E402
from check_public_api import check_shared  # noqa: E402
from compare_backends import compare_reports  # noqa: E402
import ledger_state  # noqa: E402

SCENARIO = 'SIM-ACCOUNT-METADATA-EFFECTS'
OPEN_SCENARIO = 'SIM-ACCOUNT-METADATA-HISTORICAL-MISSING'
NUMBER_SCENARIO = 'SIM-CODEC-NUMBER-BCD-DECODE'
STATE_PUBLICATION = 'SIM-OUTPUT-STATE-PUBLICATION'
MISSING_SCENARIO = 'SIM-SYNTHETIC-UNIMPLEMENTED-OUTPUT'


def unimplemented_scenario():
    """Provides an unsupported Target fixture independently of the live migration status."""
    return {
        'id': MISSING_SCENARIO,
        'observation': 'behavior_trace',
        'row_sources': {'*': 'Report'},
        'legacy': {'test': 'SimTest.StatePublicationRetriesOnlyAFailedRegistryUpdate', 'host': 'SUPPORTED'},
        'target': {'test': None, 'host': 'NOT_APPLICABLE', 'reason': 'Synthetic missing implementation'},
        'differential': 'NOT_APPLICABLE',
        'implementation': 'TARGET_NOT_IMPLEMENTED',
        'mutation_scope': {
            'legacy': {
                'entry': 'services/sim/src/sim_state_handle.cpp#SimStateHandle::ProcessIccCardState',
                'sites': {
                    'BV-REGISTRY-RETRY-REMOVED':
                        'services/sim/src/sim_state_handle.cpp#SimStateHandle::ProcessIccCardState',
                },
            },
        },
    }


class Frozen(ledger_state.FrozenSources):
    SCRIPTS = (backend_selector, diagnosis, trace_source, evidence, guardrail)


def scenario(name):
    """Returns a private copy of one registered scenario."""
    if name == MISSING_SCENARIO:
        return unimplemented_scenario()
    return copy.deepcopy(next(row for row in capabilities() if row['id'] == name))


def rows(*outputs, status='DEFINED', expected=None):
    """Builds trace rows with one input per row."""
    return [{'id': f'step-{index}/result', 'input': f'input-{index}', 'status': status, 'output': output,
             **({'expected': expected[index]} if expected else {})} for index, output in enumerate(outputs)]


def case(name, scenario_id, trace_rows, status='PASS'):
    """Builds one executed case that recorded behavior rows."""
    source = {SCENARIO: 'WriteName/ReloadViews', OPEN_SCENARIO: 'WriteName/ReloadViews',
              MISSING_SCENARIO: 'Report', 'SIM-RADIO-PROTOCOL-TIMEOUT-ISOLATION': 'TriggerFirstRoundTimeout'}
    trace = {'format': 'behavior_trace/1', 'seed': 7, 'reviewed_inputs': True,
             'rows': [{'source': source.get(scenario_id), **row} for row in trace_rows]}
    return {'id': name, 'scenario': scenario_id, 'status': status, 'valid_xml': True, 'unsafe_runtime': False,
            'details': {'gtest': status, 'properties': {'behavior_trace': json.dumps(trace)}, 'failures': []}}


def report(scenario_id, legacy, target=None, head='0' * 40, failed=()):
    """Builds a dual report with the real comparison; failed names backends whose case failed."""
    status = {side: 'FAIL' if side in failed else 'PASS' for side in ('legacy', 'target')}
    tests = scenario(scenario_id)
    cases = {'legacy': [case(tests['legacy']['test'], scenario_id, legacy, status['legacy'])],
             'target': [case(tests['target']['test'] or 'Absent.Case', scenario_id, target,
                             status['target'])] if target else []}
    backends = {side: {'status': status[side] if found else 'BLOCKED', 'cases': found}
                for side, found in cases.items()}
    required = [scenario_id] if tests['differential'] == 'SUPPORTED' else []
    return {'head': head, 'uncommitted_files': [], 'commands': [{'name': 'host-build', 'status': 'PASS'}],
            'cases': cases['legacy'] + cases['target'], 'backend_reports': backends,
            'differential': compare_reports(backends['legacy'], backends['target'], required)}


class BehaviorComparisonTest(Frozen):
    def test_equal_backends_pass_and_a_difference_names_row_input_and_position(self):
        """G01 and G02."""
        self.assertEqual(report(SCENARIO, rows('a', 'b'), rows('a', 'b'))['differential']['overall'], 'PASS')
        result = report(SCENARIO, rows('a', '0816802'), rows('a', '08'))['differential']
        self.assertEqual(result['overall'], 'FAIL')
        self.assertEqual([(row['row'], row['input'], row['legacy'], row['target'], row['first_divergence'])
                          for row in result['differences']], [('step-1/result', 'input-1', '0816802', '08', 2)])

    def test_unapproved_difference_fails_and_open_difference_never_passes(self):
        """G06."""
        left, right = ({'seed': 7, 'rows': rows(text)} for text in 'ab')
        self.assertIn('CD-04', approved_decisions())
        self.assertNotIn('CD-05', approved_decisions())
        self.assertNotIn('LD-01', approved_decisions())
        approved = compare_traces('S', left, right, {'step-0/result': 'CD-04'})
        self.assertEqual((len(approved['approved']), approved['differences']), (1, []))
        for decision in ('CD-05', 'LD-01'):
            refused = compare_traces('S', left, right, {'step-0/result': decision})
            self.assertEqual(refused['differences'][0]['reason'], 'UNAPPROVED_DECISION')
        for state in ('DECISION_OPEN', 'REACHABILITY_UNPROVEN'):
            result = report(SCENARIO, rows('a', status=state), rows('b', status=state))['differential']
            self.assertEqual((result['overall'], len(result['open_differences'])), ('BLOCKED', 1))

    def test_different_inputs_or_seed_are_not_a_business_result(self):
        left = {'seed': 7, 'rows': rows('a', 'b')}
        for right in ({'seed': 7, 'rows': rows('a')}, {'seed': 8, 'rows': rows('a', 'b')},
                      {'seed': 7, 'rows': rows('a', 'b', status='DECISION_OPEN')}):
            result = compare_traces('S', left, right)
            self.assertEqual(([row['reason'] for row in result['engineering']], result['differences']),
                             (['INPUT_MISMATCH'], []))

    def test_changed_legacy_value_and_malformed_trace_are_rejected(self):
        trace = {'rows': rows('a', expected=['b'])}
        self.assertEqual(oracle_mismatches('S', 'legacy', trace)[0]['expected'], 'b')
        for broken in ([], rows('a') * 2, rows('a', status='IGNORED')):
            with self.assertRaises(ValueError):
                load_trace(case('A.B', 'S', broken))

    def test_scenario_without_recorded_rows_is_missing(self):
        result = report(SCENARIO, rows('a'), rows('a'))
        for item in result['backend_reports']['target']['cases']:
            item['details']['properties'] = {}
        outcome = compare_reports(*(result['backend_reports'][side] for side in ('legacy', 'target')), [SCENARIO])
        self.assertEqual((outcome['overall'], outcome['differences'][0]['missing']), ('BLOCKED', 'target'))

    def test_request_storage_is_not_a_pin_comparison(self):
        key = 'SIM-REQUEST-WAIT-RECEIPT-ISOLATION'
        contract = scenario(key)
        trace = [dict(rows('incorrect remain=2')[0], id='sync-delivery/result', source='DeliverEarlyOrSyncReply')]
        result = report(key, trace, trace)
        self.assertEqual(result['differential']['overall'], 'BLOCKED')
        forced = compare_reports(*(result['backend_reports'][side] for side in ('legacy', 'target')), [key])
        self.assertEqual(forced['differences'][0]['reason'], 'UNSUPPORTED_COMPARISON')
        result['differential'] = {'scenarios': [key], 'overall': 'PASS'}
        self.assertEqual(evidence.verdict(contract, result)['verdict'], 'NOT_RUN')

    def test_matching_outputs_do_not_hide_missing_or_misattributed_rows(self):
        for change in ({'source': None}, {'source': 'ReadStoredName'}, {'id': 'unreviewed'}):
            with self.subTest(change=change):
                lines = rows('a', 'b')
                lines[1].update(change)
                result = report(SCENARIO, lines, lines)
                self.assertEqual(result['differential']['overall'], 'FAIL')
                self.assertEqual(evidence.verdict(scenario(SCENARIO), result)['verdict'], 'FAIL')

    def test_equal_radio_outputs_require_the_reviewed_observation_sources(self):
        scenario = 'SIM-RADIO-PROTOCOL-TIMEOUT-ISOLATION'
        observation = 'round1-timeout/modem-map'
        trace = rows('unchanged')
        trace[0]['id'] = observation
        evidence = report(scenario, trace, trace)
        legacy, target = (evidence['backend_reports'][side] for side in ('legacy', 'target'))
        for backend, source in ((legacy, 'RadioProtocolController::GetRadioProtocolModemId'),
                                (target, 'SimResourceRadioRuntime::ReadCloseReceipt')):
            backend['cases'][0]['details']['properties']['behavior_observation_sources'] = json.dumps(
                {observation: source})
        self.assertEqual(compare_reports(legacy, target, [scenario])['overall'], 'PASS')
        properties = target['cases'][0]['details']['properties']
        for incorrect in ('', '{bad json', json.dumps({observation: 'derived from resource release'})):
            properties['behavior_observation_sources'] = incorrect
            result = compare_reports(legacy, target, [scenario])
            self.assertEqual(result['overall'], 'FAIL')
            self.assertEqual([(row['row'], row['backend'], row['reason']) for row in result['differences']],
                             [(observation, 'target', 'OBSERVATION_SOURCE_MISMATCH')])
            evidence['differential'] = result
            findings = diagnosis.diagnose(evidence, test_filter=scenario)['findings']
            self.assertEqual([row['type'] for row in findings], ['TEST_ENGINEERING_ERROR'])


class EvidenceRegisterTest(Frozen):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        # Some cases look at an empty source folder; the tests and variants stay those of the start.
        evidence.registered_tests()
        evidence.proof_manifests()

    def setUp(self):
        """Builds a complete register from the real rows, so a case never depends on the delivery state of a task."""
        self.data = evidence.load_tasks()
        self.scenarios = capabilities()
        self.record = {'commits': {evidence.BASELINE: {}}, 'proofs': {}}
        states = {row['id']: row.get('implementation') or
                  ('BOTH_PASS' if row['differential'] == 'SUPPORTED' else 'NOT_RUN') for row in self.scenarios}
        for fact in self.data['behavior_facts'].values():
            for row in fact.get('compatibility_evidence', []):
                status = states[row['scenario_id']]
                if status == 'NOT_RUN':
                    row.update(evidence_status=status, evidence_commit=None)
                    continue
                row.update(evidence_status=status, evidence_commit=evidence.BASELINE)
                self.record['commits'][evidence.BASELINE][row['scenario_id']] = {'verdict': status}
        for kind, known in evidence.proof_manifests().items():
            for name, entry in known.items():
                self.record['proofs'][name] = {'commit': evidence.BASELINE, 'status': 'DETECTED',
                                               'proves': evidence.proof_content(kind, entry)}
        self.reference = copy.deepcopy(self.data)

    def use_unimplemented_scenario(self):
        """Substitutes the synthetic case only in the isolated evidence register used by a counterexample."""
        fixture = unimplemented_scenario()
        row = self.row(STATE_PUBLICATION)
        row.update(scenario_id=MISSING_SCENARIO, target_entry=None,
                   target_trigger=['services/multisim/infrastructure/compatibility/events/'
                                   'legacy_output_adapter.h#PublishStateTransition'],
                   evidence_status='TARGET_NOT_IMPLEMENTED', evidence_commit=evidence.BASELINE)
        task = self.data['tasks'][row['task_id']]
        task['stage_status'].update(T3='NOT_RUN', T4='NOT_RUN')
        task.pop('suggested_target_case', None)
        self.scenarios = [fixture if item['id'] == STATE_PUBLICATION else item for item in self.scenarios]
        self.record['commits'][evidence.BASELINE][MISSING_SCENARIO] = {'verdict': 'TARGET_NOT_IMPLEMENTED'}
        self.reference = copy.deepcopy(self.data)

    def row(self, scenario_id):
        return next(row for fact in self.data['behavior_facts'].values()
                    for row in fact.get('compatibility_evidence', []) if row['scenario_id'] == scenario_id)

    def found(self):
        return '\n'.join(evidence.problems(self.data, self.scenarios, self.record, reference=self.reference))

    def test_complete_register_is_consistent(self):
        self.assertEqual(self.found(), '')

    def test_pre_register_baseline_still_protects_sim_associations(self):
        self.reference.pop('legacy_evidence_review')
        self.assertEqual(self.found(), '')
        self.data['tasks']['P1.1-T01']['sim_ids'] = []
        self.assertIn('P1.1-T01: sim_ids lost', self.found())

    def test_claim_without_legacy_execution_is_rejected(self):
        """G03: neither a missing Legacy case nor a Target-only record supports a claim."""
        entry = next(row for row in self.scenarios if row['id'] == SCENARIO)
        entry['legacy']['test'] = None
        self.assertIn('needs an executed Legacy case', self.found())
        target_only = report(SCENARIO, rows('a'), rows('a'))
        target_only['backend_reports']['legacy']['cases'] = []
        self.assertEqual(evidence.verdict(scenario(SCENARIO), target_only)['verdict'], 'NOT_RUN')

    def test_invalid_entry_case_and_scenario_are_rejected(self):
        """G04."""
        self.row(SCENARIO)['legacy_entry'] = 'services/sim/src/multi_sim_controller.cpp#MultiSimController::Absent'
        self.assertIn('legacy_entry: MultiSimController::Absent is not defined', self.found())
        self.setUp()
        self.row(SCENARIO)['target_entry'] = 'services/multisim/account/absent.cpp#A::B'
        self.assertIn('target_entry:', self.found())
        self.setUp()
        next(row for row in self.scenarios if row['id'] == SCENARIO)['legacy']['test'] = 'Absent.Case'
        self.assertIn('legacy case Absent.Case does not exist', self.found())
        self.setUp()
        next(row for row in self.scenarios if row['id'] == SCENARIO).pop('observation')
        self.assertIn('does not record behavior rows', self.found())
        self.setUp()
        self.row(SCENARIO)['scenario_id'] = 'SIM-ABSENT'
        self.assertIn('scenario SIM-ABSENT is not registered', self.found())

    def test_missing_target_cannot_be_registered_as_pass(self):
        """G05."""
        self.use_unimplemented_scenario()
        self.row(MISSING_SCENARIO)['evidence_status'] = 'BOTH_PASS'
        self.assertIn('BOTH_PASS needs a production Target entry', self.found())

    def test_missing_target_exemption_ends_with_the_implementation(self):
        self.use_unimplemented_scenario()
        row = self.row(MISSING_SCENARIO)
        row['target_trigger'] = ['services/multisim/account/topology_metadata.cpp#SetDisplayName']
        self.assertIn(f'connect the Target to {MISSING_SCENARIO}', self.found())
        row['target_trigger'] = ['services/multisim/account/*absent*.cpp']
        self.assertIn('provides a Target implementation', self.found())
        row.update(evidence_status='NOT_RUN', evidence_commit=None)
        self.assertIn('provides a Target implementation', self.found())
        row.update(evidence_status='TARGET_NOT_IMPLEMENTED', target_trigger=[])
        self.assertIn('needs a target_trigger', self.found())

    def test_recorded_target_sources_end_every_exemption(self):
        """The triggers have to find the implementations that were once written, including header-only ones."""
        self.use_unimplemented_scenario()
        commit = json.loads(guardrail.DEFECTS.read_text())['defects'][0]['commit']
        if not guardrail.has_commit(commit):
            self.skipTest(f'commit {commit} is not available')
        prefix = 'telephony_core_service/'
        names = evidence.git('ls-tree', '-r', '--name-only', commit, '--', prefix + 'services/multisim').stdout.split()
        with tempfile.TemporaryDirectory() as directory, patch.object(evidence, 'CORE', Path(directory)), \
                patch.object(evidence, 'TEST', Path(directory) / 'services/multisim/test'):
            for name in names:
                if not name.startswith(prefix + 'services/multisim/test/') and name.endswith(('.cpp', '.h')):
                    path = Path(directory) / name[len(prefix):]
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_text(evidence.git('show', f'{commit}:{name}').stdout)
            evidence.target_sources.cache_clear()
            try:
                for row in evidence.rows_of(self.data):
                    if row['evidence_status'] == 'TARGET_NOT_IMPLEMENTED':
                        self.assertTrue(evidence.triggered(row, self.data), row['behavior_id'])
            finally:
                evidence.target_sources.cache_clear()

    def test_task_cannot_progress_before_its_behaviors_passed(self):
        for change in ({'status': 'ACCEPTED'}, {'stage_status': {'T3': 'DONE'}},
                       {'stage_status': {'T3': 'HOST_IMPLEMENTED', 'T4': 'NOT_RUN'}},
                       {'stage_status': {'T4': 'COMPONENT_PASS'}}):
            for status in ('TARGET_NOT_IMPLEMENTED', 'NOT_RUN'):
                self.setUp()
                self.data['tasks']['P2.4-T01'].update(change)
                self.row(NUMBER_SCENARIO)['evidence_status'] = status
                self.assertIn(f'P2.4-T01: the task reports progress, but SIM-014.NUMBER-BCD-DECODE is {status}',
                              self.found())
        self.setUp()
        self.row(SCENARIO)['evidence_status'] = 'FAIL'
        self.assertIn('the two backends differ', self.found())

    def test_a_receipt_counts_as_progress_like_an_entry_in_the_ledger(self):
        for stages, scope, status, refused in (
                (['T3', 'T4'], 'COMPONENT', 'NOT_RUN', True), (['T4'], 'HOST', 'NOT_RUN', True), (['T3'], 'HOST', 'NOT_RUN', True),
                (['T3', 'T4'], 'HOST', 'BOTH_PASS', False), (['T3'], 'PARTIAL', 'NOT_RUN', False), (['T1', 'T2'], 'PARTIAL', 'NOT_RUN', False)):
            self.setUp()
            self.row(NUMBER_SCENARIO)['evidence_status'] = status
            self.data['tasks']['P2.4-T01']['_delivery'] = {'stages': stages, 'scope': scope}
            found = evidence.progress_problems(self.data, evidence.rows_of(self.data))
            self.assertEqual(refused, any('SIM-014.NUMBER-BCD-DECODE is NOT_RUN' in text for text in found), (stages, scope, status))
        self.setUp()
        for row in evidence.rows_of(self.data):
            if row['task_id'] == 'P2.4-T01':
                self.row(row['scenario_id'])['evidence_status'] = 'NOT_RUN'
        self.data['tasks']['P2.4-T01']['_delivery'] = {'stages': ['T3'], 'scope': 'PARTIAL'}
        self.assertIn('no registered behavior passed', '\n'.join(evidence.progress_problems(self.data, evidence.rows_of(self.data))))

    def test_a_receipt_needs_evidence_rows_for_a_task_that_never_had_them(self):
        # Any card of the list will do; which cards still are on it changes with every delivery.
        key = next(key for key in self.data['legacy_evidence_review']['compatibility_evidence_migration']['pending_tasks']
                   if key in self.data['tasks'] and not (self.data['tasks'][key].get('stage_status') or {}).get('T3'))
        for stages, refused in ((['T2'], False), (['T3'], True), (['T4'], True)):
            self.data['tasks'][key]['_delivery'] = {'stages': stages, 'scope': 'PARTIAL'}
            found = '\n'.join(evidence.migration_problems(self.data, evidence.rows_of(self.data)))
            self.assertEqual(refused, f'{key}: progress since the baseline needs evidence rows' in found, stages)

    def test_delivered_behavior_cannot_disappear(self):
        self.data['behavior_facts']['SIM-014']['compatibility_evidence'].pop(0)
        self.data['tasks']['P2.4-T01']['compatibility_testing']['required_behaviors'].pop(0)
        self.scenarios = [row for row in self.scenarios if row['id'] != NUMBER_SCENARIO]
        self.assertIn('SIM-014.NUMBER-BCD-DECODE: a registered behavior was removed', self.found())
        plan = self.data['legacy_evidence_review']['compatibility_evidence_migration']
        for reason in ('approved by the architecture review', 'CD-05'):
            plan['retired_behaviors'] = {'SIM-014.NUMBER-BCD-DECODE': reason}
            self.assertIn('a registered behavior was removed', self.found())
        plan['retired_behaviors'] = {'SIM-014.NUMBER-BCD-DECODE': 'CD-04'}
        self.assertEqual(self.found(), '')
        plan['baseline_commit'] = 'f' * 40
        self.assertIn('baseline_commit is fixed', self.found())

    def test_delivered_claim_cannot_become_weaker(self):
        for change, text in (({'verification_mode': 'DECISION_PENDING'}, 'verification_mode changed'),
                             ({'scenario_id': SCENARIO}, 'scenario_id changed'),
                             ({'mutations': []}, 'the registered BV-NUMBER-FF-EMPTY was dropped')):
            self.setUp()
            self.row(NUMBER_SCENARIO).update(change)
            self.assertIn('SIM-014.NUMBER-BCD-DECODE: ' + text, self.found())
        self.setUp()
        self.use_unimplemented_scenario()
        removed = 'services/multisim/absent/*number*'
        test_row = self.row(MISSING_SCENARIO)
        behavior = test_row['behavior_id']
        test_row['target_trigger'].append(removed)
        self.reference = copy.deepcopy(self.data)
        test_row['target_trigger'].remove(removed)
        self.assertIn('was removed before both backends passed', self.found())
        plan = self.data['legacy_evidence_review']['compatibility_evidence_migration']
        plan['trigger_changes'] = {behavior: {removed: '   '}}
        self.assertIn('was removed before both backends passed', self.found())
        plan['trigger_changes'] = {behavior: {removed: 'another row covers this source'}}
        self.assertEqual(self.found(), '')
        self.setUp()
        self.data['tasks']['P1.2-T01']['sim_ids'] = []
        self.assertIn('P1.2-T01: sim_ids lost', self.found())
        self.setUp()
        self.use_unimplemented_scenario()
        self.row(MISSING_SCENARIO).update(evidence_status='NOT_RUN', evidence_commit=None, target_trigger=[])
        self.assertIn('needs a target_trigger', self.found())
        self.setUp()
        self.data['tasks']['P2.4-T01']['stage_status'] = {'T3': 'PARTIAL_ALL_IMPLEMENTED'}
        for row in self.data['behavior_facts']['SIM-014']['compatibility_evidence']:
            row.update(evidence_status='NOT_RUN', evidence_commit=None)
        self.assertIn('T3 reports a partial implementation, but no registered behavior passed', self.found())

    def test_an_explanation_cannot_remove_a_trigger_that_finds_a_source(self):
        """Removing the trigger that matches a new Target file would hide it; no explanation allows that."""
        row = self.row(NUMBER_SCENARIO)
        trigger = 'services/multisim/card/records/codec/*number*'
        row.update(evidence_status='NOT_RUN', evidence_commit=None, target_trigger=[trigger])
        self.reference = copy.deepcopy(self.data)
        row['target_trigger'].clear()
        self.data['legacy_evidence_review']['compatibility_evidence_migration']['trigger_changes'] = {
            'SIM-014.NUMBER-BCD-DECODE': {trigger: 'not needed any more'}}
        with tempfile.TemporaryDirectory() as directory, patch.object(evidence, 'CORE', Path(directory)), \
                patch.object(evidence, 'TEST', Path(directory) / 'services/multisim/test'):
            path = Path(directory) / 'services/multisim/card/records/codec/cphs_number.cpp'
            path.parent.mkdir(parents=True)
            path.write_text('std::string Decode(const std::string &hex)\n{\n    return hex;\n}\n')
            evidence.target_sources.cache_clear()
            try:
                found = self.found()
            finally:
                evidence.target_sources.cache_clear()
        self.assertIn('SIM-014.NUMBER-BCD-DECODE: the removed target_trigger services/multisim/card/records/codec/'
                      '*number* still finds a Target source', found)

    def test_decision_must_concern_the_task(self):
        row = self.row(NUMBER_SCENARIO)
        row.update(verification_mode='DECISION_PENDING', evidence_status='NOT_RUN', evidence_commit=None,
                   open_decision='LD-01')
        self.assertIn('open_decision LD-01 does not concern P2.4-T01', self.found())
        row.update(verification_mode='APPROVED_DIFFERENCE', open_decision=None, approved_decision='CD-03')
        self.assertIn('decision CD-03 is not a contract of P2.4-T01', self.found())

    def test_separate_slice_can_be_delivered_alone(self):
        """A CPHS source ends only the CPHS exemption, so the open slice of the task can be delivered."""
        with tempfile.TemporaryDirectory() as directory, patch.object(evidence, 'CORE', Path(directory)), \
                patch.object(evidence, 'TEST', Path(directory) / 'services/multisim/test'):
            path = Path(directory) / 'services/multisim/card/records/codec/cphs_codec.cpp'
            path.parent.mkdir(parents=True)
            path.write_text('std::string DecodeCphsName(const std::string &hex)\n{\n    return hex;\n}\n')
            evidence.target_sources.cache_clear()
            try:
                candidates = {
                    'SIM-014.CPHS-NAME-DECODE': 'services/multisim/card/records/codec/*cphs*',
                    'SIM-014.NUMBER-BCD-DECODE': 'services/multisim/card/records/codec/*number*',
                }
                rows_under_test = [row for row in evidence.rows_of(self.data) if row['behavior_id'] in candidates]
                for row in rows_under_test:
                    row['target_trigger'] = [candidates[row['behavior_id']]]
                data = {'behavior_facts': {'SIM-014': {'compatibility_evidence': rows_under_test}},
                        'tasks': {'P2.4-T01': {}}}
                found = {row['behavior_id'] for row in rows_under_test if evidence.triggered(row, data)}
            finally:
                evidence.target_sources.cache_clear()
        self.assertEqual(found, {'SIM-014.CPHS-NAME-DECODE'})

    def test_variant_must_belong_to_the_scenario_and_be_detected(self):
        self.row(NUMBER_SCENARIO)['mutations'] = ['BV-NAME-STORED-ONLY']
        self.assertIn('which is not a case of ' + NUMBER_SCENARIO, self.found())
        for change, text in (({'status': 'NOT_DETECTED'}, 'does not prove'), ({'proves': 'other'}, 'does not prove'),
                             ({'commit': 'f' * 40}, 'no execution of BV-NUMBER-FF-EMPTY')):
            self.setUp()
            self.record['proofs']['BV-NUMBER-FF-EMPTY'].update(change)
            self.assertIn(text, self.found())

    def test_same_case_cannot_prove_a_mutation_outside_the_registered_function(self):
        contract = scenario(NUMBER_SCENARIO)
        row = self.row(NUMBER_SCENARIO)
        variant = evidence.proof_manifests()['mutations']['BV-NUMBER-FF-EMPTY']
        self.assertTrue(evidence.in_mutation_scope(row, contract, variant))
        self.assertFalse(evidence.in_mutation_scope(row, contract, dict(variant, backend='target')))
        self.assertFalse(evidence.in_mutation_scope(row, contract, dict(variant, file='services/sim/src/sim_utils.cpp')))
        self.assertFalse(evidence.in_mutation_scope(dict(row, legacy_entry=row['target_entry']), contract, variant))
        contract['mutation_scope']['legacy']['sites'][variant['id']] = row['legacy_entry']
        self.assertFalse(evidence.in_mutation_scope(row, contract, variant))

    def test_same_file_unrelated_write_cannot_prove_a_presence_read(self):
        name = 'SIM-ACCOUNT-CARD-PRESENCE'
        contract = scenario(name)
        variant = dict(evidence.proof_manifests()['mutations']['BV-TARGET-REMOVAL-SKIPS-STORE'],
                       case=contract['target']['test'])
        contract['mutation_scope']['target']['sites'][variant['id']] = (
            variant['file'] + '#SimTopologyService::RemoveSlotAccounts')
        self.assertFalse(evidence.in_mutation_scope(self.row(name), contract, variant))

    def test_response_stage_must_belong_to_the_executed_case(self):
        name = 'SIM-RADIO-PROTOCOL-MEMBER-ROUTE-FREEZE'
        contract = scenario(name)
        variant = evidence.proof_manifests()['mutations']['BV-RADIO-RUNTIME-PHASE-MEMBER-COUNT-TARGET']
        self.assertTrue(evidence.in_mutation_scope(self.row(name), contract, variant))
        other = 'MigrationP11T01.PresenceFollowsThePhysicalCard'
        contract['target']['test'] = other
        self.assertFalse(evidence.in_mutation_scope(self.row(name), contract, dict(variant, case=other)))

    def test_a_correct_label_and_an_unused_read_cannot_prove_a_constant_output(self):
        contract = scenario('SIM-ACCOUNT-CARD-PRESENCE')
        self.assertEqual(trace_source.collection_errors(contract, 'target'), [])
        source = 'std::string ReadPresence(int slot) const\n{\n    simQuery_.IsValidData(slot);\n    return "present";\n}'
        with patch.object(Path, 'read_text', return_value=source):
            errors = trace_source.collection_errors(contract, 'target')
        self.assertEqual(errors[0]['reason'], 'OBSERVATION_VALUE_DISCONNECTED')

    def test_a_real_read_used_only_as_expected_cannot_prove_the_actual_value(self):
        call = 'trace.Check("ReadPresence", "first/has-card", input, driver.ReadPresence(slot), "present");'
        self.assertFalse(trace_source.checked_output(call, '/has-card', ['ReadPresence']))
        timeout = 'return {failed, issued, true};'
        self.assertFalse(trace_source.returned_observation('auto ignored = ReadCloseReceipt();' + timeout,
                                                           2, ['ReadCloseReceipt']))

    def test_rows_without_trace_or_with_other_inputs_are_not_evidence(self):
        for change in ({'reviewed_inputs': False}, None):
            value = report(SCENARIO, rows('a'), rows('a'))
            for side in value['backend_reports'].values():
                properties = side['cases'][0]['details']['properties']
                trace = json.loads(properties.pop('behavior_trace'))
                if change:
                    properties['behavior_trace'] = json.dumps({**trace, **change})
            value['differential'] = compare_reports(*(value['backend_reports'][side] for side in
                                                      ('legacy', 'target')), [SCENARIO])
            for observation in ('behavior_trace', None):
                self.assertEqual(evidence.verdict({**scenario(SCENARIO), 'observation': observation},
                                                  value)['verdict'], 'NOT_RUN')

    def test_call_is_not_a_definition(self):
        with tempfile.TemporaryDirectory() as directory, patch.object(evidence, 'CORE', Path(directory)):
            (Path(directory) / 'a.cpp').write_text(
                'void A::Run()\n{\n    if (B::Use(1)) {\n        B::Call();\n    }\n}\n')
            self.assertIsNone(evidence.entry_problem('a.cpp#A::Run'))
            for name in ('B::Use', 'B::Call', 'A::Absent'):
                self.assertTrue(evidence.entry_problem('a.cpp#' + name), name)

    def test_failed_execution_and_unrelated_commit_are_rejected(self):
        """G07, and a recorded FAIL that the ledger calls a pass."""
        row = self.row(SCENARIO)
        self.record['commits'][row['evidence_commit']][SCENARIO]['verdict'] = 'FAIL'
        self.assertIn('the recorded execution says FAIL, not BOTH_PASS', self.found())
        self.setUp()
        self.row(SCENARIO)['evidence_commit'] = 'a9bef03500fe3881f7e20c3ae3e29ec3d9f541a8'
        self.assertIn('no execution of ' + SCENARIO, self.found())
        self.record['commits']['f' * 40] = self.record['commits'][evidence.BASELINE]
        self.row(SCENARIO)['evidence_commit'] = 'f' * 40
        self.assertIn('is not part of the current history', self.found())

    def test_decision_claims_follow_the_approved_register(self):
        row = self.row(SCENARIO)
        row.update(verification_mode='APPROVED_DIFFERENCE', approved_decision='CD-05')
        self.assertIn('decision CD-05 is not approved', self.found())
        self.setUp()
        self.row(OPEN_SCENARIO).update(evidence_status='BOTH_PASS')
        self.assertIn('does not fit the claim DECISION_PENDING', self.found())
        self.setUp()
        next(row for row in self.scenarios if row['id'] == SCENARIO)['approved_rows'] = {'row': 'CD-07'}
        self.assertIn("unapproved decisions ['CD-07']", self.found())
        next(row for row in self.scenarios if row['id'] == SCENARIO)['approved_rows'] = {'row': 'CD-03'}
        self.assertIn('the claim does not name that decision', self.found())

    def test_required_behaviors_and_scenarios_need_rows(self):
        self.data['tasks']['P1.1-T01']['compatibility_testing']['required_behaviors'].append('SIM-022.NEW')
        self.assertIn('required behavior SIM-022.NEW has no evidence row', self.found())
        self.setUp()
        self.data['behavior_facts']['SIM-033']['compatibility_evidence'] = []
        self.assertIn('SIM-OUTPUT-ACCOUNT-CALLBACK: scenario records behavior rows but no task claims them',
                      self.found())

    def test_component_history_is_lossless_and_cannot_mask_progress(self):
        card = self.data['tasks']['P2.1-T01']
        component = card['admission']['component_review']
        self.assertEqual(evidence.migration_problems(self.data, evidence.rows_of(self.data)), [])
        for mapping, key, value in [(component, 'T3', 'OTHER'), (component, 'T1', 'fake'),
                                    (card['stage_status'], 'T2', 'NEW'), (card['stage_status'], 'T4', 'PASS'),
                                    (card, 'status', 'ACCEPTED'), (card['admission'], 'decision_exclusions', {})]:
            with self.subTest(key=key, value=value):
                original = mapping.get(key)
                mapping[key] = value
                self.assertIn('P2.1-T01: progress since the baseline needs evidence rows',
                              evidence.migration_problems(self.data, evidence.rows_of(self.data)))
                if original is None:
                    del mapping[key]
                else:
                    mapping[key] = original

    def test_migration_list_only_shrinks(self):
        plan = self.data['legacy_evidence_review']['compatibility_evidence_migration']
        pending = next(key for key in plan['pending_tasks']
                       if self.data['tasks'][key].get('sim_ids') and self.data['tasks'][key]['status'] != 'REUSE_HOST_SAMPLE_PRODUCT_OPEN')
        plan['pending_tasks'].append('P1.1-T01')
        self.assertIn('must leave pending_tasks', self.found())
        self.setUp()
        self.data['legacy_evidence_review']['compatibility_evidence_migration']['pending_tasks'].remove(pending)
        self.assertIn(f'{pending}: task has neither evidence rows nor a migration entry', self.found())
        self.setUp()
        self.data['tasks'][pending]['status'] = 'REUSE_HOST_SAMPLE_PRODUCT_OPEN'
        self.assertIn(f'{pending}: progress since the baseline needs evidence rows', self.found())
        self.setUp()
        self.reference['legacy_evidence_review']['compatibility_evidence_migration']['pending_tasks'].remove(pending)
        self.assertIn(f'{pending}: a migrated task cannot return', self.found())
        self.setUp()
        self.data['tasks']['P9.9-T01'] = dict(self.data['tasks']['P2.2-T01'])
        self.data['legacy_evidence_review']['compatibility_evidence_migration']['pending_tasks'].append('P9.9-T01')
        self.assertIn('P9.9-T01: new tasks cannot join pending_tasks', self.found())

    def test_only_clean_reports_become_evidence(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'result.json'
            head = evidence.git('rev-parse', 'HEAD').stdout.strip()
            for change, text in (({'head': 'f' * 40}, 'not part of the current history'),
                                 ({'uncommitted_files': ['a.cpp']}, 'clean commit'),
                                 ({'uncommitted_files': None}, 'clean commit')):
                path.write_text(json.dumps({'head': head, 'uncommitted_files': [], **change}))
                with self.assertRaisesRegex(ValueError, text):
                    evidence.verified_report(path)

    def test_admission_needs_every_kind_of_evidence_for_the_current_source(self):
        head = evidence.git('rev-parse', 'HEAD').stdout.strip()
        task, row = self.data['tasks']['P1.1-T02'], self.row(SCENARIO)
        self.data['behavior_facts']['SIM-023']['compatibility_evidence'] = [row]
        task['compatibility_testing']['missing_evidence'] = []
        for fact in task['sim_ids']:
            self.data['behavior_facts'][fact]['open_items'] = []
        comparison = report(SCENARIO, rows('a'), rows('a'), head)
        proof = {'format': evidence.PROOF_FORMAT, 'action': 'mutate', 'head': head, 'uncommitted_files': [],
                 'results': []}
        real = evidence.git
        real_decisions = evidence.governance.admission
        # Decision items are checked separately at the end; the evidence rules are isolated from them here.
        with tempfile.TemporaryDirectory() as directory, patch.object(evidence, 'problems', return_value=[]), \
                patch.object(evidence, 'git') as git, \
                patch.object(evidence.governance, 'admission', return_value=([], [])) as decisions:
            for name in row['mutations']:
                entry = evidence.proof_manifests()['mutations'][name]
                result = dict(entry, status='DETECTED', recovered=True, proves=evidence.proof_content('mutations', entry))
                proof['results'].append(result)
                for key, label, status in (('baseline_report', 'before-' + entry['backend'], 'PASS'),
                                           ('report', name, 'FAIL'),
                                           ('recovery_report', 'recovery-' + entry['backend'], 'PASS')):
                    path = Path(directory) / 'runs' / label / ('sim-' + name) / 'result.json'
                    path.parent.mkdir(parents=True)
                    result[key] = str(path)
                    case = {'id': entry['case'], 'target': entry['target'], 'backend': entry['backend'],
                            'status': status, 'valid_xml': True, 'unsafe_runtime': False,
                            'details': {'gtest': status, 'failures': [entry['expected_failure']]}}
                    path.write_text(json.dumps({'commands': [{'name': 'host-build', 'status': 'PASS'}], 'cases': [case]}))
            changes = {'status': '', 'diff': ''}
            git.side_effect = lambda *args: type('Done', (), {'returncode': 0, 'stdout': changes[args[0]]}) \
                if args[0] in changes else real(*args)

            def admit(*reports):
                paths = []
                for index, value in enumerate(reports):
                    paths.append(Path(directory) / f'{index}.json')
                    paths[-1].write_text(json.dumps(value))
                return evidence.admit('P1.1-T02', paths, self.data)['status']

            self.assertEqual(admit(comparison, proof), 'PASS')
            self.assertEqual(admit(), 'BLOCKED')
            self.assertEqual(admit(comparison), 'BLOCKED')
            self.assertEqual(admit(proof), 'BLOCKED')
            self.assertEqual(admit(report(SCENARIO, rows('a'), rows('b'), head), proof), 'FAIL')
            for key, changed in (('proves', 'stale'), ('report', 'missing'), ('baseline_report', 'missing'),
                                 ('recovery_report', 'missing'), ('case', 'Different.Case')):
                invalid = copy.deepcopy(proof)
                invalid['results'][0][key] = changed
                self.assertEqual(admit(comparison, invalid), 'BLOCKED', key)
            unproven = copy.deepcopy(proof)
            unproven['results'][0]['recovered'] = False
            self.assertEqual(admit(comparison, unproven), 'BLOCKED')
            for name, value, expected in (('status', ' M a.cpp', 'BLOCKED'),
                                          ('diff', evidence.BOOKKEEPING[0] + 'any\0', 'PASS'),
                                          ('diff', 'services/any.cpp\0', 'FAIL')):
                changes.update(status='', diff='')
                changes[name] = value
                self.assertEqual(admit(comparison, proof), expected, value)
            changes['diff'] = ''
            row['evidence_status'] = 'NOT_RUN'
            self.assertEqual(admit(comparison, proof), 'BLOCKED')
            row['evidence_status'] = 'BOTH_PASS'
            task['compatibility_testing']['missing_evidence'] = ['one open case']
            self.assertEqual(admit(comparison, proof), 'BLOCKED')
            task['compatibility_testing']['missing_evidence'] = []
            self.data['behavior_facts']['SIM-023']['open_items'] = [
                {'item': 'one open fact', 'blocks': 'T3', 'tasks': ['P1.1-T02']}]
            self.assertEqual(admit(comparison, proof), 'BLOCKED')
            self.data['behavior_facts']['SIM-023']['open_items'] = []
            self.assertEqual(admit(comparison, proof), 'PASS')
            # Simulate a task without LD-01 authority even when the live base delegates it.
            evidence.governance.delegation(self.data)['routes'].pop('LD-01', None)
            prior = copy.deepcopy(self.data)
            decisions.side_effect = lambda task_id, data, trusted: real_decisions(task_id, data, prior)
            self.assertEqual(admit(comparison, proof), 'BLOCKED')
            waiting = evidence.admit('P1.1-T02', [], self.data)['waiting_for']
            ld01 = next(row for row in waiting if row['item'].startswith('LD-01 '))
            self.assertEqual((ld01['category'], ld01['ai_may_fix'], ld01['role']),
                             ('HUMAN_DECISION', False, '架构负责人与业务负责人'))
            self.assertEqual({row['category'] for row in waiting if row['item'].startswith('SIM-023.')},
                             {'EVIDENCE_NEEDED'})


class BehaviorDiagnosisTest(Frozen):
    def kinds(self, value, name=SCENARIO, registered=None):
        found = diagnosis.diagnose(value, scenarios=[registered or scenario(name)])['findings']
        return [row['type'] for row in found], found

    def test_mismatch_contains_everything_needed_to_repeat_and_correct_it(self):
        kinds, found = self.kinds(report(SCENARIO, rows('a', 'b'), rows('a', 'c')))
        self.assertEqual(kinds, ['BEHAVIOR_MISMATCH'])
        first = found[0]['first_difference']
        self.assertEqual((first['row'], first['legacy'], first['target']), ('step-1/result', 'b', 'c'))
        self.assertEqual((found[0]['task'], found[0]['behavior']), ('P1.1-T02', 'SIM-023.NAME-WRITE-EFFECTS'))
        self.assertTrue(found[0]['legacy_entry'] and found[0]['target_entry'])
        self.assertIn('--backend both --filter ' + SCENARIO, found[0]['reproduce']['both'])

    def test_each_failure_type_is_separate(self):
        broken = report(SCENARIO, rows('a'), rows('a'))
        broken['commands'][0]['status'] = 'FAIL'
        self.assertEqual(self.kinds(broken)[0], ['TEST_ENGINEERING_ERROR'])
        broken['commands'][0]['status'] = 'BLOCKED'
        self.assertEqual(self.kinds(broken)[0], ['ENVIRONMENT_MISSING'])
        crashed = report(SCENARIO, rows('a'), rows('a'))
        crashed['cases'][1]['status'] = 'CRASH'
        self.assertEqual(self.kinds(crashed)[0], ['TEST_ENGINEERING_ERROR'])
        self.assertEqual(self.kinds(report(SCENARIO, rows('a')))[0], ['EVIDENCE_MISSING'])
        self.assertEqual(self.kinds(report(MISSING_SCENARIO, rows('a')), MISSING_SCENARIO)[0],
                         ['TARGET_NOT_IMPLEMENTED'])
        self.assertEqual(self.kinds(report(OPEN_SCENARIO, rows('a')), OPEN_SCENARIO)[0], ['DECISION_OPEN'])
        self.assertEqual(self.kinds(report(SCENARIO, rows('a', expected=['b']), rows('a', expected=['a'])))[0],
                         ['LEGACY_BASELINE_CHANGED'])
        self.assertEqual(self.kinds(report(SCENARIO, rows('a'), rows('a')))[0], [])
        drifted = report(MISSING_SCENARIO, rows('a', expected=['b']), failed=['legacy'])
        self.assertEqual(self.kinds(drifted, MISSING_SCENARIO)[0],
                         ['LEGACY_BASELINE_CHANGED', 'TARGET_NOT_IMPLEMENTED'])
        self.assertEqual(self.kinds(report(SCENARIO, rows('a'), rows('a'), failed=['target']))[0],
                         ['TEST_ENGINEERING_ERROR'])
        silent = report(MISSING_SCENARIO, rows('a'))
        silent['cases'][0]['details']['properties'] = {}
        self.assertEqual(self.kinds(silent, MISSING_SCENARIO)[0], ['EVIDENCE_MISSING', 'TARGET_NOT_IMPLEMENTED'])
        absent = scenario(SCENARIO)
        absent['legacy']['test'] = 'Absent.Case'
        self.assertEqual(self.kinds(report(SCENARIO, rows('a'), rows('a')), registered=absent)[0], ['ENTRY_INVALID'])


class SharedScenarioBoundaryTest(unittest.TestCase):
    def test_shared_header_reaches_only_checked_siblings(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / 'shared'
            root.mkdir()
            (root / 'base.h').write_text('#include <string>\n')
            user = root / 'user.h'
            user.write_text('#include "base.h"\n')
            self.assertEqual(check_shared(root), {'shared/base.h', 'shared/user.h'})
            for line in ('#include "../base.h"', '#include <base.h>', '#include "absent.h"', '#include "sim_manager.h"',
                         '#include "../../framework/internal/common/observations.h"', '#include BASE'):
                user.write_text(line + '\n')
                with self.assertRaisesRegex(RuntimeError, 'depends on an implementation'):
                    check_shared(root)
            user.write_text('#include "base.h"\n')
            (root / 'base.h').write_text('#include "sim_manager.h"\n')
            with self.assertRaisesRegex(RuntimeError, 'depends on an implementation'):
                check_shared(root)


class LiveRegisterTest(unittest.TestCase):
    """The real ledger, scenarios, variants and sources of this version."""
    def test_current_register_is_consistent(self):
        self.assertEqual('\n'.join(evidence.problems(evidence.load_tasks())), '')

    def test_manifests_name_real_code_cases_and_rows(self):
        manifest = json.loads(guardrail.DEFECTS.read_text())
        variants = json.loads(guardrail.VARIANTS.read_text())['variants']
        names = [row['id'] for row in manifest['defects'] + variants]
        self.assertEqual(len(names), len(set(names)))
        for name in [*manifest['overlay'], *manifest['bindings']]:
            self.assertTrue((TEST / name).exists(), name)
        registered = evidence.registered_tests()
        recorded = {'.'.join(pair) for path in manifest['bindings'] for pair in
                    evidence.re.findall(r'^TEST\((\w+), (\w+)\)', (TEST / path).read_text(), evidence.re.M)}
        tasks = evidence.load_tasks()['tasks']
        for row in manifest['defects']:
            self.assertIn(row['legacy_case'], registered)
            self.assertIn(row['target_case'], recorded)
            self.assertNotIn(row['target_case'], registered)
            self.assertIn(row['task'], tasks)
            self.assertEqual(scenario(row['scenario'])['legacy']['test'], row['legacy_case'])
            self.assertTrue(row['differing_rows'] and row['matching_rows'], row['id'])
        for row in variants:
            self.assertIn(row['case'], registered)
            self.assertEqual((guardrail.CORE / row['file']).read_text().count(row['original']), 1, row['id'])
            self.assertNotEqual(row['original'], row['variant'])
            self.assertTrue(row['expected_failure'], row['id'])

    def test_replay_builds_the_current_cases_with_the_build_lists_they_need(self):
        """The recorded commit knows neither the include directories nor the sources that a case has gained since."""
        overlay = {name for entry in json.loads(guardrail.DEFECTS.read_text())['overlay'] for name in guardrail.files_below(entry)}
        read = {name: (guardrail.REPO / name).read_text() for name in overlay if name.endswith(('.cpp', '.gn', '.gni'))}
        lists = '\n'.join(text for name, text in read.items() if not name.endswith('.cpp'))
        own = {Path(name).name for name in overlay}
        for name, text in read.items():
            for header in evidence.re.findall(r'^#include "([\w.]+)"', text, evidence.re.M):
                places = {path.parent.relative_to(guardrail.CORE).as_posix() for area in ('utils', 'services/sim')
                          for path in (guardrail.CORE / area).rglob(header)}
                if places and header not in own:
                    self.assertTrue([place for place in places if f'"{place}"' in lists], f'{name} includes {header}')
        self.assertIn('utils/codec/src/asn1_decoder.cpp', lists, 'the sources behind these headers are linked as well')
        self.assertEqual([], [name for name in overlay if '/cases/target/' in name],
                         'a driver of the current Target follows the current contracts, which the recorded Target lacks')

    def test_replay_configures_the_current_build_in_the_recorded_tree(self):
        """The current build list uses arguments and Host files that the recorded commit does not have."""
        manifest = json.loads(guardrail.DEFECTS.read_text())
        host = (guardrail.TEST_PATH / 'framework/internal/host').as_posix()
        overlay = {name for entry in manifest['overlay'] for name in guardrail.files_below(entry)}
        for name in ('BUILD.gn', 'gn/BUILD.gn', 'gn/BUILDCONFIG.gn'):
            self.assertIn(f'{host}/{name}', overlay, 'the build files refer to one another and move together')
        used = {f'{host}/{name}' for name in evidence.re.findall(
            r'"\$test_root/framework/internal/host/([\w/]+\.(?:cpp|h))"', (guardrail.TEST / 'framework/internal/host/BUILD.gn').read_text())}
        self.assertTrue(used)
        for name in overlay:
            if name.endswith(('.cpp', '.h')):
                used |= {os.path.normpath(Path(name).parent / header) for header in evidence.re.findall(
                    r'^#include "(\.\./[^"]+)"', (guardrail.REPO / name).read_text(), evidence.re.M)}
        for commit in {row['commit'] for row in manifest['defects']}:
            if not guardrail.has_commit(commit):
                self.skipTest('the recorded commit is not in this clone')
            recorded = set(guardrail.git('ls-tree', '-r', '--name-only', commit, text=True).splitlines())
            self.assertEqual(set(), used - recorded - overlay, f'{commit[:12]} lacks files that the current cases need')

    def test_replay_checks_the_driver_that_really_runs(self):
        """The registry names the driver of the current Target; the recorded Target runs through its own binding."""
        manifest = json.loads(guardrail.DEFECTS.read_text())
        private = json.loads(guardrail.capability_overlay(manifest['defects'], manifest['bindings']))
        cases = {row['scenario']: row['target_case'] for row in manifest['defects']}
        checked = [row for row in private['scenarios'] if row['id'] in cases and 'target' in row.get('collection_checks', {})]
        self.assertTrue(checked, 'the collection checks stay switched on')
        for row in checked:
            driver = row['collection_checks']['target']['driver']
            source = {target: name for name, target in manifest['bindings'].items()}.get('cases/' + driver)
            self.assertTrue(source, f"{row['id']} is checked against {driver}")
            suite, name = cases[row['id']].split('.')
            text = (TEST / source).read_text()
            self.assertIn(f'TEST({suite}, {name})', text)
            for method, check in row['collection_checks']['target']['methods'].items():
                (_, body), = trace_source.cpp_bodies(text, method)
                self.assertTrue(trace_source.returned_observation(body, check.get('field'), check['requires']), method)


class DefectProofTest(Frozen):
    def test_build_failure_and_crash_are_not_detections(self):
        """G13."""
        with self.assertRaisesRegex(guardrail.EngineeringError, 'not executed'):
            guardrail.executed({'cases': []}, 'A.B')
        for status in ('CRASH', 'TIMEOUT', 'NOT_RUN'):
            with self.assertRaisesRegex(guardrail.EngineeringError, 'did not end regularly'):
                guardrail.executed({'cases': [{**case('A.B', 'S', rows('a')), 'status': status}]}, 'A.B')
        self.assertEqual(guardrail.overall([{'status': 'DETECTED'}, {'status': 'TEST_ENGINEERING_ERROR'}]),
                         ('BLOCKED', 2))
        self.assertEqual(guardrail.overall([{'status': 'DETECTED'}, {'status': 'NOT_DETECTED'}]), ('FAIL', 1))
        self.assertEqual(guardrail.overall([]), ('BLOCKED', 2))
        self.assertEqual(guardrail.overall([{'status': 'DETECTED'}]), ('PASS', 0))

    def test_only_the_named_business_assertion_counts(self):
        failed = case('A.B', 'S', rows('a'), 'FAIL')
        failed['details']['failures'] = ['BEHAVIOR_MISMATCH row=other input=x']
        self.assertIsNone(guardrail.business_failure(failed, 'BEHAVIOR_MISMATCH row=named '))
        self.assertTrue(guardrail.business_failure(failed, 'BEHAVIOR_MISMATCH row=other '))

    def test_replay_needs_the_named_rows_to_differ_and_the_others_to_match(self):
        defect = {'id': 'HD', 'legacy_case': scenario(SCENARIO)['legacy']['test'],
                  'target_case': scenario(SCENARIO)['target']['test'], 'differing_rows': ['step-1/result'],
                  'matching_rows': ['step-0/result']}
        self.assertEqual(guardrail.judge_defect(defect, report(SCENARIO, rows('a', 'b'), rows('a', 'c')))['status'],
                         'DETECTED')
        for target in (rows('a', 'b'), rows('c', 'c')):
            self.assertEqual(guardrail.judge_defect(defect, report(SCENARIO, rows('a', 'b'), target))['status'],
                             'NOT_DETECTED')
        with self.assertRaises(guardrail.EngineeringError):
            guardrail.judge_defect(defect, report(SCENARIO, rows('a', 'b'), rows('a')))
        unsettled = report(SCENARIO, rows('a', 'b', status='DECISION_OPEN'), rows('a', 'c', status='DECISION_OPEN'))
        with self.assertRaises(guardrail.EngineeringError):
            guardrail.judge_defect(defect, unsettled)
        self.assertEqual(guardrail.judge_defect({**defect, 'unsettled': 'LD-01'}, unsettled)['status'],
                         'OPEN_DIFFERENCE_DETECTED')

    def test_missing_commit_is_an_environment_problem(self):
        self.assertFalse(guardrail.has_commit('f' * 40))


if __name__ == '__main__':
    unittest.main()
