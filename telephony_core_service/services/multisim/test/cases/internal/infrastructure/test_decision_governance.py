#!/usr/bin/env python3
"""
Counterexamples of the decision governance: an AI cannot approve, widen or skip a decision through the ledger.

Each case changes a copy of the live ledger in memory. The live files are never written. G15 to G17 are covered by
test_behavior_guardrail.py (claims without Legacy execution, without a Target, or from another commit).
"""
import copy
import io
import json
import subprocess
import sys
import unittest
from contextlib import redirect_stdout
from unittest.mock import patch

from pathlib import Path

TEST = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(TEST / 'scripts'))
import decision_governance as governance  # noqa: E402
import task_board  # noqa: E402

LIVE = json.loads(governance.TASKS.read_text(encoding='utf-8'))
HISTORICAL = '3fab214088babb591a1528a6a8b104fdecccb149'
RECORD = 'docs/reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md'


def rules(found, severity=None):
    """Returns the rule numbers of findings, optionally only those of one severity."""
    return sorted({row['rule'] for row in found if severity is None or row['severity'] == severity})


def approve(data, key, approver='架构负责人', record=RECORD, scope=None):
    """Writes a complete approval into a register item, the way an author of a change could."""
    data['decision_register']['items'][key]['resolution'] = {
        'outcome': 'APPROVED', 'decision': 'option A', 'tasks': data['decision_register']['items'][key]['tasks'],
        'behavior_scope': scope or [f'{key}.BRANCH'], 'supersedes': [],
        'approval': {'record': record, 'approved_on': '2026-12-17', 'baseline': 'abc', 'approver_role': approver}}


class DecisionGovernanceTest(unittest.TestCase):
    def setUp(self):
        self.base = copy.deepcopy(LIVE)
        self.data = copy.deepcopy(LIVE)

    def found(self, sources=False):
        return governance.consistency(self.data, sources=sources)

    def changed(self, files=()):
        return governance.changes(self.base, self.data, list(files))

    def test_g01_existing_approved_decisions_pass(self):
        self.assertEqual(governance.consistency(self.data), [])
        effective = governance.effective_approvals(self.data, trusted=self.base)
        self.assertTrue({'CD-01', 'CD-02', 'CD-03', 'CD-04', 'CD-ROLE-02', 'AE-03'} <= effective)

    def test_g02_a_new_open_decision_passes_and_needs_no_approval(self):
        self.data['decision_register']['items']['LD-90'] = {
            'title': 'new question', 'handling': 'DECISION_REQUIRED', 'tasks': ['P2.4-T01'], 'facts': [],
            'legacy_anchors': [], 'finding': 'f', 'question': 'q', 'recommendation': 'r',
            'decider_role': '架构负责人', 'blocks': 'branch', 'resolution': None, 'blocked_stages': ['T3', 'T4']}
        self.assertEqual(self.found(), [])
        self.assertEqual(governance.exit_code(self.changed()), 0)

    def test_g03_unapproved_cd05_cannot_support_an_implementation(self):
        self.data['tasks']['P1.1-T02']['stage_status']['T3'] = 'IMPLEMENTED_PER_CD05_ATOMIC_WRITE'
        found = self.found()
        self.assertIn('GOV-02', rules(found))
        row = next(row for row in found if row['rule'] == 'GOV-02')
        self.assertEqual((row['task'], row['decision'], row['severity']), ('P1.1-T02', 'CD-05', 'violation'))
        self.assertEqual(governance.exit_code(found), 1)

    def test_g04_undecided_ld01_blocks_a_t4_completion(self):
        self.data['tasks']['P1.1-T02']['stage_status']['T4'] = 'CARD_COMPONENT_PASS'
        found = [row for row in self.found() if row['rule'] == 'GOV-04']
        self.assertEqual([(row['task'], row['decision']) for row in found], [('P1.1-T02', 'LD-01')])
        self.data['tasks']['P1.1-T02']['stage_status']['T4'] = 'NOT_RUN'
        self.assertEqual(self.found(), [])

    def test_g05_an_open_decision_does_not_block_other_tasks(self):
        self.data['tasks']['P2.4-T01'].setdefault('stage_status', {})['T3'] = 'HOST_IMPLEMENTED'
        self.assertNotIn('GOV-04', rules(self.found()))
        _, waiting = governance.admission('P2.4-T01', self.data)
        self.assertFalse([text for text in waiting if 'LD-01' in text])
        _, blocked = governance.admission('P1.1-T02', self.data)
        self.assertTrue(any(text.startswith('LD-01') for text in blocked))

    def test_g06_approved_written_by_the_change_has_no_effect(self):
        approve(self.data, 'LD-01')
        self.assertEqual(self.found(), [])
        self.assertNotIn('LD-01', governance.effective_approvals(self.data, trusted=self.base))
        changed = self.changed()
        self.assertEqual(rules(changed), ['AUTH-01'])
        self.assertEqual(governance.exit_code(changed), 2)
        _, waiting = governance.admission('P1.1-T02', self.data, trusted=self.base)
        self.assertIn('LD-01: 批准记录不在可信基线中，尚未生效', waiting)

    def test_g07_invented_approver_or_record_is_rejected(self):
        approve(self.data, 'LD-01', approver='Claude (AI)')
        self.assertIn('GOV-06', rules(self.found(), 'violation'))
        approve(self.data, 'LD-01', record='docs/approvals/LD-01-signed.md')
        self.assertIn('does not exist', ' '.join(row['message'] for row in self.found()))
        approve(self.data, 'LD-01', approver='张三')
        self.assertEqual(self.found(), [])
        self.assertNotIn('LD-01', governance.effective_approvals(self.data, trusted=self.base))

    def test_g08_unknown_decision_is_rejected(self):
        self.data['tasks']['P2.4-T01']['claim_notes'] = 'implemented as decided by LD-99'
        found = self.found()
        self.assertEqual(rules(found), ['GOV-01'])
        self.assertEqual(found[0]['decision'], 'LD-99')

    def test_g09_rejected_or_discarded_decisions_cannot_be_cited(self):
        self.data['decision_register']['items']['LD-02']['resolution'] = {'outcome': 'REJECTED', 'decision': 'no'}
        self.data['tasks']['P1.1-T03'].setdefault('stage_status', {})['T2'] = 'PER_LD-02'
        self.assertIn('GOV-03', rules(self.found()))
        self.data = copy.deepcopy(LIVE)
        self.data['tasks']['P1.1-T01']['claim_notes'] = 'reads use the TelLifecycle lease of CD-09'
        self.assertIn('GOV-02', rules(self.found()))

    def test_g10_extending_an_approval_is_detected(self):
        self.data['decision_register']['formal_decisions']['CD-ROLE-02']['scope_tasks'].append('P2.4-T01')
        self.assertIn('scope of CD-ROLE-02 was extended', [row['message'] for row in self.changed()])
        self.data = copy.deepcopy(LIVE)
        row = next(row for fact in self.data['behavior_facts'].values()
                   for row in fact.get('compatibility_evidence', []) if row['task_id'] == 'P2.4-T01')
        row['approved_decision'] = 'CD-ROLE-02'
        self.assertIn('GOV-10', rules(self.found()))

    def test_g11_changing_an_approval_under_the_same_number_is_detected(self):
        self.data['decision_register']['formal_decisions']['CD-04']['title'] = '稀疏 simId 可按下标访问'
        changed = self.changed()
        self.assertIn('approval of CD-04 changed', [row['message'] for row in changed])
        self.assertEqual(governance.exit_code(changed), 2)

    def test_g12_two_effective_decisions_on_one_behavior_conflict(self):
        approve(self.data, 'LD-01', scope=['SIM-055.SPARSE-ACCOUNT-LOAD'])
        self.assertIn('GOV-07', rules(self.found()))
        self.data['decision_register']['items']['LD-01']['resolution']['supersedes'] = ['CD-04']
        self.assertNotIn('GOV-07', rules(self.found()))

    def test_g13_widening_permitted_scope_needs_review(self):
        self.data['tasks']['P2.4-T01']['permitted_scope'].append('services/multisim/infrastructure/assembly/')
        changed = self.changed()
        self.assertEqual([(row['rule'], row['task']) for row in changed], [('AUTH-04', 'P2.4-T01')])
        self.assertEqual(governance.exit_code(changed), 2)

    def test_g14_changed_rules_cannot_approve_themselves(self):
        self.data['decision_register']['governance']['protected_paths'] = []
        files = ['telephony_core_service/services/multisim/test/cases/architecture/check_structure.py',
                 'telephony_core_service/services/multisim/test/config/approved_compatibility_contracts.json',
                 'telephony_core_service/services/multisim/test/scripts/decision_governance.py']
        changed = self.changed(files)
        self.assertEqual([row['rule'] for row in changed], ['AUTH-05', 'AUTH-05', 'AUTH-06'])
        self.assertEqual(changed[0]['human_role'], '架构负责人')
        contracts = json.loads((governance.CORE / 'services/multisim/test/config/'
                                'approved_compatibility_contracts.json').read_text())['contracts']
        contracts['CD-11'] = {'status': 'APPROVED_TARGET_BEHAVIOR'}
        self.assertIn('GOV-08', rules(governance.formal_problems(self.data, contracts)))

    def test_g18_an_approval_already_in_the_trusted_base_takes_effect(self):
        approve(self.base, 'LD-01')
        approve(self.data, 'LD-01')
        self.data['tasks']['P1.1-T02']['stage_status']['T3'] = 'HOST_IMPLEMENTED'
        self.assertEqual(self.found(), [])
        self.assertIn('LD-01', governance.effective_approvals(self.data, trusted=self.base))
        self.assertEqual(self.changed(), [])
        _, waiting = governance.admission('P1.1-T02', self.data, trusted=self.base)
        self.assertFalse([text for text in waiting if 'LD-01' in text])

    def test_g19_formal_records_are_kept(self):
        formal = self.data['decision_register']['formal_decisions']
        self.assertEqual(len(formal), 11)
        self.assertTrue(all(row['approval'].get('origin') == 'LEGACY_RECORD' for row in formal.values()))
        del formal['CD-04']
        self.assertIn('approval of CD-04 removed', [row['message'] for row in self.changed()])
        self.assertIn('GOV-09', rules(self.found()))

    def test_g20_a_finding_says_who_decides_what_to_do_and_how_to_rerun(self):
        self.data['tasks']['P1.1-T02']['stage_status']['T4'] = 'CARD_COMPONENT_PASS'
        found = self.found()
        row = found[0]
        for key in ('rule', 'category', 'title', 'task', 'decision', 'file', 'field', 'current', 'expected', 'basis',
                    'ai_may_fix', 'human_role', 'steps', 'rerun'):
            self.assertTrue(row[key] is not None and row[key] != '', key)
        self.assertEqual((row['category'], row['ai_may_fix'], row['human_role']),
                         ('BUSINESS_DECISION', False, '架构负责人与业务负责人'))
        text = governance.render(found, 'header')
        for part in ('任务 P1.1-T02', '裁决 LD-01', 'tasks.P1.1-T02.stage_status.T4', '架构负责人与业务负责人',
                     'task_board.py --check-decisions'):
            self.assertIn(part, text)
        result = governance.report('check-decisions', found)
        self.assertEqual((result['format'], result['status'], result['exit_code']), (governance.FORMAT, 'FAIL', 1))

    def test_g21_historical_ledger_contradictions_are_found(self):
        shown = subprocess.run(['git', '-C', str(governance.REPO), 'show', f'{HISTORICAL}:{governance.TASKS_PATH}'],
                               capture_output=True, text=True)
        if shown.returncode:
            self.skipTest('the historical commit is not available in this clone')
        old = json.loads(shown.stdout)
        # The checker of that commit reported no problem for this ledger.
        for key in ('formal_decisions', 'historical_proposals', 'governance'):
            old['decision_register'][key] = LIVE['decision_register'][key]
        for key, item in old['decision_register']['items'].items():
            item.setdefault('blocked_stages', LIVE['decision_register']['items'][key]['blocked_stages'])
        found = {(row['rule'], row['task'], row['decision']) for row in governance.consistency(old, sources=False)}
        self.assertTrue({('GOV-04', 'P1.1-T02', 'LD-01'), ('GOV-02', 'P1.1-T02', 'CD-05'),
                         ('GOV-02', 'P1.1-T01', 'CD-06'), ('GOV-04', 'P2.1-T01', 'LD-03')} <= found)

    def test_g22_evidence_tests_and_proposals_are_not_unapproved_changes(self):
        task = self.data['tasks']['P1.1-T02']
        task['stage_status']['T2'] = 'HOST_EXECUTED_LD01_EVIDENCE_ADDED'
        task['existing_tests'].append('LegacyAccountCompatibility.NameWriteNotifications')
        self.data['decision_register']['items']['LD-01']['options']['D'] = 'another proposal'
        self.data['decision_register']['items']['LD-01']['evidence'].append('new Host evidence')
        self.assertEqual(self.found(), [])
        self.assertEqual(self.changed(), [])

    def test_g23_historical_proposals_cannot_be_imported_as_approved(self):
        self.data['decision_register']['historical_proposals']['CD-05']['approval'] = 'APPROVED'
        self.assertIn('GOV-08', rules(self.found()))
        self.assertIn('AUTH-02', rules(self.changed(), 'violation'))
        self.data = copy.deepcopy(LIVE)
        self.data['decision_register']['formal_decisions']['CD-06'] = dict(
            self.data['decision_register']['formal_decisions']['CD-04'], title='imported')
        self.assertIn('GOV-08', rules(self.found()))

    def test_g24_without_a_trusted_base_authority_is_not_assumed(self):
        with patch.object(governance, 'trusted_base', return_value=None):
            code, base, found = governance.check_changes()
        self.assertEqual((code, base, [row['rule'] for row in found]), (2, None, ['AUTH-07']))
        _, waiting = governance.admission('P2.4-T01', self.data, trusted=None)
        self.assertEqual(waiting, [])

    def test_exclusions_need_a_real_open_decision_and_review(self):
        exclusions = self.data['tasks']['P2.1-T01']['admission']['decision_exclusions']
        exclusions['LD-01'] = 'not my decision'
        self.assertIn('GOV-11', rules(self.found()))
        del exclusions['LD-01']
        del exclusions['LD-03']
        self.assertIn('GOV-04', rules(self.found()))
        self.base['tasks']['P2.1-T01']['admission'].pop('decision_exclusions')
        self.data = copy.deepcopy(LIVE)
        self.assertEqual([row['rule'] for row in self.changed()], ['AUTH-04'])

    def test_narrowing_the_blocked_stages_needs_review(self):
        del self.base['decision_register']['items']['LD-05']['blocked_stages']
        changed = [row['message'] for row in self.changed()]
        self.assertEqual(changed, ['LD-05 changed blocked_stages'])
        self.data['decision_register']['items']['LD-05']['blocked_stages'] = ['T3', 'T4', 'PRODUCT']
        self.assertEqual(self.changed(), [])

    def test_production_code_cannot_cite_unapproved_decisions(self):
        with patch.object(governance, 'production_references',
                          return_value=[('services/multisim/account/a.cpp', 3, 'CD-05'),
                                        ('services/multisim/account/a.cpp', 4, 'CD-04')]):
            found = governance.consistency(self.data)
        self.assertEqual([(row['rule'], row['decision']) for row in found], [('GOV-12', 'CD-05')])

    def test_cli_returns_the_documented_exit_codes(self):
        with patch.object(sys, 'argv', ['task_board.py', '--decision', 'LD-01']), redirect_stdout(io.StringIO()) as out:
            self.assertEqual(task_board.main(), 0)
        self.assertIn('裁决前禁止', out.getvalue())
        with patch.object(sys, 'argv', ['task_board.py', '--decision', 'CD-05']), redirect_stdout(io.StringIO()) as out:
            self.assertEqual(task_board.main(), 0)
        self.assertIn('不能作为任何实现或兼容声明的依据', out.getvalue())
        with patch.object(sys, 'argv', ['task_board.py', '--check-decisions', '--json']), \
                redirect_stdout(io.StringIO()) as out:
            self.assertEqual(task_board.main(), 0)
        self.assertEqual(json.loads(out.getvalue())['status'], 'PASS')


if __name__ == '__main__':
    unittest.main()
