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
    trace = {'format': 'behavior_trace/1', 'seed': 7, 'rows': trace_rows}
    return {'id': name, 'scenario': scenario_id, 'status': status, 'valid_xml': True, 'unsafe_runtime': False,
            'details': {'gtest': status, 'properties': {'behavior_trace': json.dumps(trace)}, 'failures': []}}


def report(scenario_id, legacy, target=None, head='0' * 40, **status):
    """Builds a dual report with the real comparison."""
    tests = scenario(scenario_id)
    cases = {'legacy': [case(tests['legacy']['test'], scenario_id, legacy, status.get('legacy', 'PASS'))],
             'target': [case(tests['target']['test'] or 'Absent.Case', scenario_id, target,
                             status.get('target', 'PASS'))] if target else []}
    backends = {side: {'status': status.get(side, 'PASS') if found else 'BLOCKED', 'cases': found}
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
        self.data = evidence.load_tasks()
        self.scenarios = capabilities()
        self.record = json.loads(evidence.RECORD.read_text())

    def row(self, scenario_id):
        return next(row for fact in self.data['behavior_facts'].values()
                    for row in fact.get('compatibility_evidence', []) if row['scenario_id'] == scenario_id)

    def found(self):
        return '\n'.join(evidence.problems(self.data, self.scenarios, self.record))

    def test_current_register_is_consistent(self):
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
        self.row(SCENARIO)['scenario_id'] = 'SIM-ABSENT'
        self.assertIn('scenario SIM-ABSENT is not registered', self.found())

    def test_missing_target_cannot_be_registered_as_pass(self):
        """G05."""
        self.row(MISSING_SCENARIO)['evidence_status'] = 'BOTH_PASS'
        self.assertIn('BOTH_PASS needs a production Target entry', self.found())

    def test_missing_target_exemption_ends_with_the_implementation(self):
        row = self.row(MISSING_SCENARIO)
        row['target_trigger'] = ['services/multisim/account/topology_metadata.cpp#SetDisplayName']
        self.assertIn(f'connect the Target to {MISSING_SCENARIO}', self.found())
        row['target_trigger'] = ['services/multisim/account/*absent*.cpp']
        self.assertIn('provides a Target implementation', self.found())
        row['target_trigger'] = []
        self.assertIn('needs a target_trigger', self.found())
        self.setUp()
        self.data['tasks']['P2.4-T01']['status'] = 'ACCEPTED'
        self.assertIn('task status is ACCEPTED', self.found())

    def test_failed_execution_and_unrelated_commit_are_rejected(self):
        """G07, and a recorded FAIL that the ledger calls a pass."""
        row = self.row(SCENARIO)
        self.record['commits'][row['evidence_commit']][SCENARIO]['verdict'] = 'FAIL'
        self.assertIn('the recorded execution says FAIL, not BOTH_PASS', self.found())
        self.setUp()
        self.row(SCENARIO)['evidence_commit'] = 'a9bef03500fe3881f7e20c3ae3e29ec3d9f541a8'
        self.assertIn('no execution of ' + SCENARIO, self.found())
        facts = self.record['commits'][row['evidence_commit']]
        self.record['commits']['f' * 40] = facts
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

    def test_required_behaviors_and_scenarios_need_rows(self):
        self.data['tasks']['P1.1-T01']['compatibility_testing']['required_behaviors'].append('SIM-022.NEW')
        self.assertIn('required behavior SIM-022.NEW has no evidence row', self.found())
        self.setUp()
        self.data['behavior_facts']['SIM-033']['compatibility_evidence'] = []
        self.assertIn('SIM-OUTPUT-ACCOUNT-CALLBACK: scenario records behavior rows but no task claims them',
                      self.found())

    def test_migration_list_only_shrinks(self):
        plan = self.data['legacy_evidence_review']['compatibility_evidence_migration']
        plan['pending_tasks'].append('P1.1-T01')
        self.assertIn('must leave pending_tasks', self.found())
        self.setUp()
        self.data['legacy_evidence_review']['compatibility_evidence_migration']['pending_tasks'].remove('P2.2-T01')
        self.assertIn('P2.2-T01: task has neither evidence rows nor a migration entry', self.found())
        self.setUp()
        self.data['tasks']['P2.2-T01']['status'] = 'REUSE_HOST_SAMPLE_PRODUCT_OPEN'
        self.assertIn('P2.2-T01: progress since the baseline needs evidence rows', self.found())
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

    def test_admission_needs_a_passing_report_of_the_current_commit(self):
        head = evidence.git('rev-parse', 'HEAD').stdout.strip()
        task = self.data['tasks']['P1.1-T02']
        task['compatibility_testing'].update(required_behaviors=['SIM-023.NAME-WRITE-EFFECTS'], missing_evidence=[])
        fact = self.data['behavior_facts']['SIM-023']
        fact['compatibility_evidence'] = [self.row(SCENARIO)]
        with tempfile.TemporaryDirectory() as directory, patch.object(evidence, 'problems', return_value=[]):
            path = Path(directory) / 'result.json'

            def admit(**change):
                path.write_text(json.dumps({**report(SCENARIO, rows('a'), rows('a'), head), **change}))
                return evidence.admit('P1.1-T02', [path], self.data)['status']

            self.assertEqual(evidence.admit('P1.1-T02', [], self.data)['status'], 'BLOCKED')
            self.assertEqual(admit(), 'PASS')
            self.assertEqual(admit(**{key: value for key, value in report(
                SCENARIO, rows('a'), rows('b'), head).items() if key != 'head'}), 'FAIL')
            self.assertEqual(admit(head=evidence.git('rev-parse', 'HEAD~1').stdout.strip()), 'FAIL')
            task['compatibility_testing']['missing_evidence'] = ['one open case']
            self.assertEqual(admit(), 'BLOCKED')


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
        self.assertEqual(self.kinds(report(MISSING_SCENARIO, rows('a')), MISSING_SCENARIO)[0],
                         ['TARGET_NOT_IMPLEMENTED'])
        self.assertEqual(self.kinds(report(OPEN_SCENARIO, rows('a')), OPEN_SCENARIO)[0], ['DECISION_OPEN'])
        self.assertEqual(self.kinds(report(SCENARIO, rows('a', expected=['b']), rows('a', expected=['a'])))[0],
                         ['LEGACY_BASELINE_CHANGED'])
        self.assertEqual(self.kinds(report(SCENARIO, rows('a'), rows('a')))[0], [])
        absent = scenario(SCENARIO)
        absent['legacy']['test'] = 'Absent.Case'
        self.assertEqual(self.kinds(report(SCENARIO, rows('a'), rows('a')), registered=absent)[0], ['ENTRY_INVALID'])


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
