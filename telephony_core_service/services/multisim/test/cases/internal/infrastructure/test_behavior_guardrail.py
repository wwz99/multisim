#!/usr/bin/env python3
"""Counterexamples for the behavior comparison, evidence register, diagnosis and defect proofs."""
import copy
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

TEST = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(TEST / 'scripts'))
import behavior_diagnosis as diagnosis  # noqa: E402
import behavior_evidence as evidence  # noqa: E402
import behavior_guardrail as guardrail  # noqa: E402
from backend_selector import capabilities  # noqa: E402
from behavior_trace import approved_decisions, compare_traces, load_trace, oracle_mismatches  # noqa: E402
from check_public_api import check_shared  # noqa: E402
from compare_backends import compare_reports  # noqa: E402

SCENARIO = 'SIM-ACCOUNT-METADATA-EFFECTS'
OPEN_SCENARIO = 'SIM-ACCOUNT-METADATA-HISTORICAL-MISSING'
MISSING_SCENARIO = 'SIM-CODEC-NUMBER-BCD-DECODE'


def scenario(name):
    """Returns a private copy of one registered scenario."""
    return copy.deepcopy(next(row for row in capabilities() if row['id'] == name))


def rows(*outputs, status='DEFINED', expected=None):
    """Builds trace rows with one input per row."""
    return [{'id': f'row-{index}', 'input': f'input-{index}', 'status': status, 'output': output,
             **({'expected': expected[index]} if expected else {})} for index, output in enumerate(outputs)]


def case(name, scenario_id, trace_rows, status='PASS'):
    """Builds one executed case that recorded behavior rows."""
    trace = {'format': 'behavior_trace/1', 'seed': 7, 'reviewed_inputs': True, 'rows': trace_rows}
    return {'id': name, 'scenario': scenario_id, 'status': status, 'valid_xml': True, 'unsafe_runtime': False,
            'details': {'gtest': status, 'properties': {'behavior_trace': json.dumps(trace)}, 'failures': []}}


def report(scenario_id, legacy, target=None, head='0' * 40, failed=(), registered=None):
    """Builds a dual report with the real comparison; failed names backends whose case failed."""
    status = {side: 'FAIL' if side in failed else 'PASS' for side in ('legacy', 'target')}
    tests = registered or scenario(scenario_id)
    cases = {'legacy': [case(tests['legacy']['test'], scenario_id, legacy, status['legacy'])],
             'target': [case(tests['target']['test'] or 'Absent.Case', scenario_id, target,
                             status['target'])] if target else []}
    backends = {side: {'status': status[side] if found else 'BLOCKED', 'cases': found}
                for side, found in cases.items()}
    required = [scenario_id] if tests['differential'] == 'SUPPORTED' else []
    return {'head': head, 'uncommitted_files': [], 'commands': [{'name': 'host-build', 'status': 'PASS'}],
            'cases': cases['legacy'] + cases['target'], 'backend_reports': backends,
            'differential': compare_reports(backends['legacy'], backends['target'], required)}


class BehaviorComparisonTest(unittest.TestCase):
    def test_equal_backends_pass_and_a_difference_names_row_input_and_position(self):
        """G01 and G02."""
        self.assertEqual(report(SCENARIO, rows('a', 'b'), rows('a', 'b'))['differential']['overall'], 'PASS')
        result = report(SCENARIO, rows('a', '0816802'), rows('a', '08'))['differential']
        self.assertEqual(result['overall'], 'FAIL')
        self.assertEqual([(row['row'], row['input'], row['legacy'], row['target'], row['first_divergence'])
                          for row in result['differences']], [('row-1', 'input-1', '0816802', '08', 2)])

    def test_unapproved_difference_fails_and_open_difference_never_passes(self):
        """G06."""
        left, right = ({'seed': 7, 'rows': rows(text)} for text in 'ab')
        self.assertIn('CD-04', approved_decisions())
        self.assertNotIn('CD-05', approved_decisions())
        self.assertNotIn('LD-01', approved_decisions())
        approved = compare_traces('S', left, right, {'row-0': 'CD-04'})
        self.assertEqual((len(approved['approved']), approved['differences']), (1, []))
        for decision in ('CD-05', 'LD-01'):
            refused = compare_traces('S', left, right, {'row-0': decision})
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


class EvidenceRegisterTest(unittest.TestCase):
    def setUp(self):
        """Builds a complete register from the real rows, so a case never depends on the delivery state of a task."""
        self.data = evidence.load_tasks()
        self.scenarios = capabilities()
        self.record = {'commits': {evidence.BASELINE: {}}, 'proofs': {}}
        states = {row['id']: row.get('implementation') or 'BOTH_PASS' for row in self.scenarios}
        for fact in self.data['behavior_facts'].values():
            for row in fact.get('compatibility_evidence', []):
                status = states[row['scenario_id']]
                row.update(evidence_status=status, evidence_commit=evidence.BASELINE)
                self.record['commits'][evidence.BASELINE][row['scenario_id']] = {'verdict': status}
        for kind, known in evidence.proof_manifests().items():
            for name, entry in known.items():
                self.record['proofs'][name] = {'commit': evidence.BASELINE, 'status': 'DETECTED',
                                               'proves': evidence.proof_content(kind, entry)}
        self.reference = copy.deepcopy(self.data)

    def row(self, scenario_id):
        return next(row for fact in self.data['behavior_facts'].values()
                    for row in fact.get('compatibility_evidence', []) if row['scenario_id'] == scenario_id)

    def found(self):
        return '\n'.join(evidence.problems(self.data, self.scenarios, self.record, reference=self.reference))

    def prepare_unimplemented(self, scenario_id=MISSING_SCENARIO, *, extra_trigger=None):
        """Resets one in-memory scenario copy to TARGET_NOT_IMPLEMENTED without touching live files."""
        entry = next(row for row in self.scenarios if row['id'] == scenario_id)
        entry['target']['test'] = None
        entry['target']['host'] = 'NOT_APPLICABLE'
        entry['differential'] = 'NOT_APPLICABLE'
        entry['implementation'] = 'TARGET_NOT_IMPLEMENTED'
        for dataset in (self.data, self.reference):
            row = next(item for fact in dataset['behavior_facts'].values()
                       for item in fact.get('compatibility_evidence', []) if item['scenario_id'] == scenario_id)
            row.update(target_entry=None, evidence_status='TARGET_NOT_IMPLEMENTED',
                       target_trigger=['services/multisim/card/records/codec/absent_primary.cpp#Decode*',
                                       'services/multisim/card/records/codec/absent_secondary.cpp#Decode*'])
            if extra_trigger:
                row['target_trigger'].append(extra_trigger)
            task = dataset['tasks'][row['task_id']]
            task['status'] = 'T1_T2_READY'
            task['stage_status'] = {'T3': 'AWAIT_CHARACTERIZATION', 'T4': 'NOT_RUN'}
            task.pop('suggested_target_case', None)
        self.record['commits'][evidence.BASELINE][scenario_id] = {'verdict': 'TARGET_NOT_IMPLEMENTED'}
        return self.row(scenario_id)

    def prepare_open_decision(self, scenario_id=OPEN_SCENARIO, decision_id='LD-SYNTHETIC-OPEN'):
        """Resets one in-memory scenario copy to DECISION_PENDING backed by a synthetic open decision."""
        entry = next(row for row in self.scenarios if row['id'] == scenario_id)
        entry['target']['test'] = None
        entry['target']['host'] = 'NOT_APPLICABLE'
        entry['differential'] = 'NOT_APPLICABLE'
        entry['implementation'] = 'DECISION_OPEN'
        entry['open_decision'] = decision_id
        for dataset in (self.data, self.reference):
            fact_id, row = next((fid, item) for fid, fact in dataset['behavior_facts'].items()
                                for item in fact.get('compatibility_evidence', [])
                                if item['scenario_id'] == scenario_id)
            dataset['decision_register']['items'][decision_id] = {
                'title': 'Synthetic undecided register entry',
                'handling': 'DECISION_REQUIRED',
                'tasks': [row['task_id']],
                'facts': [fact_id],
                'finding': 'Synthetic finding',
                'recommendation': 'Synthetic recommendation',
                'decider_role': 'Architecture owner',
                'blocks': 'Synthetic branch',
                'resolution': None,
            }
            row.update(verification_mode='DECISION_PENDING', target_entry=None, approved_decision=None,
                       open_decision=decision_id, evidence_status='DECISION_OPEN', mutations=[])
        self.record['commits'][evidence.BASELINE][scenario_id] = {'verdict': 'DECISION_OPEN'}
        return self.row(scenario_id), decision_id

    def test_current_register_is_consistent(self):
        ref = evidence.reference_ledger()
        if not ref or 'legacy_evidence_review' not in ref:
            previous = evidence.git('show', 'HEAD~1:' + evidence.TASKS.relative_to(evidence.REPO).as_posix())
            ref = json.loads(previous.stdout) if previous.returncode == 0 else None
        if not ref or 'legacy_evidence_review' not in ref:
            ref = evidence.load_tasks()
        self.assertEqual('\n'.join(evidence.problems(evidence.load_tasks(), reference=ref)), '')
        self.assertEqual(self.found(), '')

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
        row = self.prepare_unimplemented()
        row['evidence_status'] = 'BOTH_PASS'
        self.assertIn('BOTH_PASS needs a production Target entry', self.found())

    def test_missing_target_exemption_ends_with_the_implementation(self):
        row = self.prepare_unimplemented()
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
                self.row(MISSING_SCENARIO)['evidence_status'] = status
                self.assertIn(f'P2.4-T01: the task reports progress, but SIM-014.NUMBER-BCD-DECODE is {status}',
                              self.found())
        self.setUp()
        self.row(SCENARIO)['evidence_status'] = 'FAIL'
        self.assertIn('the two backends differ', self.found())

    def test_delivered_behavior_cannot_disappear(self):
        self.data['behavior_facts']['SIM-014']['compatibility_evidence'].pop(0)
        self.data['tasks']['P2.4-T01']['compatibility_testing']['required_behaviors'].pop(0)
        self.scenarios = [row for row in self.scenarios if row['id'] != MISSING_SCENARIO]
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
                             ({'target_trigger': ['services/multisim/absent/*']}, 'target_trigger ['),
                             ({'mutations': []}, 'the registered BV-NUMBER-FF-EMPTY was dropped')):
            self.setUp()
            self.prepare_unimplemented().update(change)
            self.assertIn('SIM-014.NUMBER-BCD-DECODE: ' + text, self.found())
        self.setUp()
        removed = self.prepare_unimplemented()['target_trigger'].pop()
        self.assertIn('was removed before both backends passed', self.found())
        plan = self.data['legacy_evidence_review']['compatibility_evidence_migration']
        plan['trigger_changes'] = {'SIM-014.NUMBER-BCD-DECODE': {removed: '   '}}
        self.assertIn('was removed before both backends passed', self.found())
        plan['trigger_changes'] = {'SIM-014.NUMBER-BCD-DECODE': {removed: 'another row covers this source'}}
        self.assertEqual(self.found(), '')
        self.setUp()
        self.data['tasks']['P1.2-T01']['sim_ids'] = []
        self.assertIn('P1.2-T01: sim_ids lost', self.found())
        self.setUp()
        self.prepare_unimplemented().update(evidence_status='NOT_RUN', evidence_commit=None, target_trigger=[])
        self.assertIn('needs a target_trigger', self.found())
        self.setUp()
        for scenario_id in ('SIM-CODEC-NUMBER-BCD-DECODE', 'SIM-CODEC-CPHS-NAME-DECODE', 'SIM-CODEC-NAME-DECODE'):
            self.prepare_unimplemented(scenario_id)
        self.data['tasks']['P2.4-T01']['stage_status'] = {'T3': 'PARTIAL_ALL_IMPLEMENTED'}
        self.assertIn('T3 reports a partial implementation, but no registered behavior passed', self.found())

    def test_an_explanation_cannot_remove_a_trigger_that_finds_a_source(self):
        """Removing the trigger that matches a new Target file would hide it; no explanation allows that."""
        trigger = 'services/multisim/card/records/codec/*number*'
        row = self.prepare_unimplemented(extra_trigger=trigger)
        row['target_trigger'].remove(trigger)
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
        _, other_decision = self.prepare_open_decision()
        row = self.prepare_unimplemented()
        row.update(verification_mode='DECISION_PENDING', evidence_status='NOT_RUN', evidence_commit=None,
                   open_decision=other_decision)
        self.assertIn(f'open_decision {other_decision} does not concern P2.4-T01', self.found())
        row.update(verification_mode='APPROVED_DIFFERENCE', open_decision=None, approved_decision='CD-03')
        self.assertIn('decision CD-03 is not a contract of P2.4-T01', self.found())

    def test_separate_slice_can_be_delivered_alone(self):
        """A CPHS source ends only the CPHS exemption, so the open slice of the task can be delivered."""
        self.row('SIM-CODEC-CPHS-NAME-DECODE')['target_trigger'] = [
            'services/multisim/card/records/codec/cphs_codec.cpp']
        with tempfile.TemporaryDirectory() as directory, patch.object(evidence, 'CORE', Path(directory)), \
                patch.object(evidence, 'TEST', Path(directory) / 'services/multisim/test'), \
                patch.object(evidence, 'registered_tests', return_value=set()):
            path = Path(directory) / 'services/multisim/card/records/codec/cphs_codec.cpp'
            path.parent.mkdir(parents=True)
            path.write_text('std::string DecodeCphsName(const std::string &hex)\n{\n    return hex;\n}\n')
            evidence.target_sources.cache_clear()
            try:
                found = {row['behavior_id'] for row in evidence.rows_of(self.data)
                         if evidence.triggered(row, self.data)}
            finally:
                evidence.target_sources.cache_clear()
        self.assertEqual(found, {'SIM-014.CPHS-NAME-DECODE'})

    def test_variant_must_belong_to_the_scenario_and_be_detected(self):
        self.row(MISSING_SCENARIO)['mutations'] = ['BV-NAME-STORED-ONLY']
        self.assertIn('which is not a case of ' + MISSING_SCENARIO, self.found())
        for change, text in (({'status': 'NOT_DETECTED'}, 'does not prove'), ({'proves': 'other'}, 'does not prove'),
                             ({'commit': 'f' * 40}, 'no execution of BV-NUMBER-FF-EMPTY')):
            self.setUp()
            self.record['proofs']['BV-NUMBER-FF-EMPTY'].update(change)
            self.assertIn(text, self.found())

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
        open_row, _ = self.prepare_open_decision()
        open_row.update(evidence_status='BOTH_PASS')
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
        pending_task = plan['pending_tasks'][0]
        plan['pending_tasks'].append('P1.1-T01')
        self.assertIn('must leave pending_tasks', self.found())
        self.setUp()
        self.data['legacy_evidence_review']['compatibility_evidence_migration']['pending_tasks'].remove(pending_task)
        self.assertIn(f'{pending_task}: task has neither evidence rows nor a migration entry', self.found())
        self.setUp()
        self.data['tasks'][pending_task]['status'] = 'REUSE_HOST_SAMPLE_PRODUCT_OPEN'
        self.assertIn(f'{pending_task}: progress since the baseline needs evidence rows', self.found())
        self.setUp()
        self.reference['legacy_evidence_review']['compatibility_evidence_migration']['pending_tasks'].remove(
            pending_task)
        self.assertIn(f'{pending_task}: a migrated task cannot return', self.found())
        self.setUp()
        self.data['tasks']['P9.9-T01'] = dict(self.data['tasks'][pending_task])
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
        for fact in self.data['behavior_facts'].values():
            if 'compatibility_evidence' in fact:
                fact['compatibility_evidence'] = [
                    item for item in fact['compatibility_evidence'] if item.get('task_id') != 'P1.1-T02'
                ]
        self.data['behavior_facts']['SIM-023']['compatibility_evidence'].append(row)
        task['compatibility_testing']['missing_evidence'] = []
        for fact in task['sim_ids']:
            self.data['behavior_facts'][fact]['open_items'] = []
        comparison = report(SCENARIO, rows('a'), rows('a'), head)
        proof = {'format': evidence.PROOF_FORMAT, 'action': 'mutate', 'head': head, 'uncommitted_files': [],
                 'results': [{'id': name, 'status': 'DETECTED', 'recovered': True} for name in row['mutations']]}
        real = evidence.git
        real_decisions = evidence.governance.admission
        # Decision items are checked separately at the end; the evidence rules are isolated from them here.
        with tempfile.TemporaryDirectory() as directory, patch.object(evidence, 'problems', return_value=[]), \
                patch.object(evidence, 'git') as git, \
                patch.object(evidence.governance, 'admission', return_value=([], [])) as decisions:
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


class BehaviorDiagnosisTest(unittest.TestCase):
    def kinds(self, value, name=SCENARIO, registered=None):
        found = diagnosis.diagnose(value, scenarios=[registered or scenario(name)])['findings']
        return [row['type'] for row in found], found

    def test_mismatch_contains_everything_needed_to_repeat_and_correct_it(self):
        kinds, found = self.kinds(report(SCENARIO, rows('a', 'b'), rows('a', 'c')))
        self.assertEqual(kinds, ['BEHAVIOR_MISMATCH'])
        first = found[0]['first_difference']
        self.assertEqual((first['row'], first['legacy'], first['target']), ('row-1', 'b', 'c'))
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
        missing_entry = {**scenario(MISSING_SCENARIO), 'target': {'test': None, 'host': 'NOT_APPLICABLE'},
                         'differential': 'NOT_APPLICABLE', 'implementation': 'TARGET_NOT_IMPLEMENTED'}
        open_entry = {**scenario(OPEN_SCENARIO), 'target': {'test': None, 'host': 'NOT_APPLICABLE'},
                      'differential': 'NOT_APPLICABLE', 'implementation': 'DECISION_OPEN',
                      'open_decision': 'LD-SYNTHETIC-OPEN'}
        self.assertEqual(self.kinds(report(MISSING_SCENARIO, rows('a'), registered=missing_entry),
                                    registered=missing_entry)[0], ['TARGET_NOT_IMPLEMENTED'])
        self.assertEqual(self.kinds(report(OPEN_SCENARIO, rows('a'), registered=open_entry),
                                    registered=open_entry)[0], ['DECISION_OPEN'])
        self.assertEqual(self.kinds(report(SCENARIO, rows('a', expected=['b']), rows('a', expected=['a'])))[0],
                         ['LEGACY_BASELINE_CHANGED'])
        self.assertEqual(self.kinds(report(SCENARIO, rows('a'), rows('a')))[0], [])
        drifted = report(MISSING_SCENARIO, rows('a', expected=['b']), failed=['legacy'], registered=missing_entry)
        self.assertEqual(self.kinds(drifted, registered=missing_entry)[0],
                         ['LEGACY_BASELINE_CHANGED', 'TARGET_NOT_IMPLEMENTED'])
        self.assertEqual(self.kinds(report(SCENARIO, rows('a'), rows('a'), failed=['target']))[0],
                         ['TEST_ENGINEERING_ERROR'])
        silent = report(MISSING_SCENARIO, rows('a'), registered=missing_entry)
        silent['cases'][0]['details']['properties'] = {}
        self.assertEqual(self.kinds(silent, registered=missing_entry)[0],
                         ['EVIDENCE_MISSING', 'TARGET_NOT_IMPLEMENTED'])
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


class DefectProofTest(unittest.TestCase):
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
                  'target_case': scenario(SCENARIO)['target']['test'], 'differing_rows': ['row-1'],
                  'matching_rows': ['row-0']}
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
