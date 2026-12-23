#!/usr/bin/env python3
"""
Counterexamples of the decision governance: an AI cannot approve, widen or skip a decision through the ledger.

Each case changes a copy of the live ledger in memory, or a throwaway git repository built from it; the live files are
never written. Every case checks the rule, the exit code and the diagnosis, then undoes the change and checks that the
finding disappears. G15 to G17 are covered by test_behavior_guardrail.py (claims without Legacy execution, without a
Target, or from another commit).
"""
import copy
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from contextlib import ExitStack, redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

TEST = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(TEST / 'scripts'))
import behavior_evidence as evidence  # noqa: E402
import decision_governance as governance  # noqa: E402
import task_board  # noqa: E402

LIVE = json.loads(governance.TASKS.read_text(encoding='utf-8'))
HISTORICAL = '3fab214088babb591a1528a6a8b104fdecccb149'
# A file that names LD-01 stands in for a signed record; the formal record of CD-01 to CD-04 never names it.
RECORD = 'docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md'
FORMAL_RECORD = 'docs/reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md'
# A task that no open decision concerns.
FREE_TASK = 'P2.4-T02'


def rules(found, severity=None):
    """Returns the rule numbers of findings, optionally only those of one severity."""
    return sorted({row['rule'] for row in found if severity is None or row['severity'] == severity})


def approve(data, key, approver='架构负责人', record=RECORD, scope=None, baseline='39c6ce28d'):
    """Writes a complete approval into a register item, the way an author of a change could."""
    data['decision_register']['items'][key]['resolution'] = {
        'outcome': 'APPROVED', 'decision': 'option A', 'tasks': list(data['decision_register']['items'][key]['tasks']),
        'behavior_scope': scope or [f'{key}.BRANCH'], 'supersedes': [],
        'approval': {'record': record, 'approved_on': '2026-12-17', 'baseline': baseline, 'approver_role': approver}}


def run_main(module, *argv):
    """Runs a command-line entry in process and returns (exit code, stdout, stderr)."""
    out, err = io.StringIO(), io.StringIO()
    with patch.object(sys, 'argv', [module.__name__ + '.py', *argv]), redirect_stdout(out), redirect_stderr(err):
        try:
            code = module.main()
        except SystemExit as stop:
            code = stop.code
    return code, out.getvalue(), err.getvalue()


class DecisionGovernanceTest(unittest.TestCase):
    def setUp(self):
        self.base = copy.deepcopy(LIVE)
        self.data = copy.deepcopy(LIVE)

    def use_pending_decisions(self):
        """Exercise the original ungranted branches independently of later live preauthorisations."""
        pending = {'LD-01', 'LD-03', 'LD-32', 'LD-33'}
        for ledger in (self.base, self.data):
            for key in pending:
                governance.delegation(ledger)['routes'].pop(key, None)
            ledger['ai_decisions'] = [row for row in ledger['ai_decisions'] if row['rule'] not in pending]

    def found(self, sources=False):
        return governance.consistency(self.data, sources=sources)

    def changed(self, files=()):
        return governance.changes(self.base, self.data, list(files))

    def assertRecovers(self):
        """Undoing the counterexample restores a clean ledger and an empty change set."""
        self.data = copy.deepcopy(self.base)
        self.assertEqual(self.found(), [])
        self.assertEqual(self.changed(), [])

    def test_g01_existing_approved_decisions_pass(self):
        self.assertEqual(governance.consistency(self.data), [])
        effective = governance.effective_approvals(self.data, trusted=self.base)
        self.assertTrue({'CD-01', 'CD-02', 'CD-03', 'CD-04', 'CD-ROLE-02', 'AE-03'} <= effective)
        self.assertEqual(governance.exit_code(self.changed()), 0)

    def test_g02_a_new_open_decision_passes_and_needs_no_approval(self):
        self.data['decision_register']['items']['LD-90'] = {
            'title': 'new question', 'handling': 'DECISION_REQUIRED', 'tasks': ['P2.4-T01'], 'facts': [],
            'legacy_anchors': [], 'finding': 'f', 'question': 'q', 'recommendation': 'r',
            'decider_role': '架构负责人', 'blocks': 'branch', 'resolution': None, 'blocked_stages': ['T3', 'T4']}
        self.assertEqual(self.found(), [])
        self.assertEqual(governance.exit_code(self.changed()), 0)
        # Registering it as already covered skips a ruling, which a person has to confirm.
        self.data['decision_register']['items']['LD-90']['handling'] = 'TARGET_CONTRACT'
        changed = self.changed()
        self.assertEqual(rules(changed), ['AUTH-03'])
        self.assertEqual(changed[0]['expected'], '由架构负责人确认归类')
        self.assertIn('新增条目改为 DECISION_REQUIRED', changed[0]['steps'][1])
        self.assertRecovers()

    def test_g03_unapproved_cd05_cannot_support_an_implementation(self):
        self.data['tasks']['P1.1-T02']['stage_status']['T3'] = 'IMPLEMENTED_PER_CD05_ATOMIC_WRITE'
        found = self.found()
        row = next(row for row in found if row['rule'] == 'GOV-02')
        self.assertEqual((row['task'], row['decision'], row['severity'], row['ai_may_fix']),
                         ('P1.1-T02', 'CD-05', 'violation', True))
        self.assertEqual(row['expected'], '删除引用，或改引对应的 LD 事项')
        self.assertEqual(governance.exit_code(found), 1)
        self.assertRecovers()

    def test_g03_every_spelling_of_a_decision_number_is_found(self):
        for text in ('cd-05', 'CD 05', 'CD_05', 'ＣＤ－０５', 'CD\u201105', 'CD\u201305', 'CD-5', 'CD-005', 'CD05_ATOMIC'):
            self.assertEqual(governance.cited(text), {'CD-05'}, text)
        self.assertEqual(governance.cited('cd-role-2 and CD_ROLE_02'), {'CD-ROLE-02'})
        for text in ('AE-1080p', 'SIM-055', 'BUILD_1', 'LD-1a'):
            self.assertEqual(governance.cited(text), set(), text)
        # Any task field counts, not only stage values and notes.
        self.data['tasks']['P1.1-T01']['acceptance_assertions'] = ['按 cd‑06 判断有卡']
        self.assertEqual([(row['rule'], row['field']) for row in self.found()],
                         [('GOV-02', 'tasks.P1.1-T01.acceptance_assertions')])
        self.assertRecovers()

    def test_g04_undecided_ld01_blocks_a_t4_completion(self):
        self.use_pending_decisions()
        self.data['tasks']['P1.1-T02']['stage_status']['T4'] = 'CARD_COMPONENT_PASS'
        found = [row for row in self.found() if row['rule'] == 'GOV-04']
        self.assertEqual([(row['task'], row['decision']) for row in found],
                         [('P1.1-T02', 'LD-01'), ('P1.1-T02', 'LD-32'), ('P1.1-T02', 'LD-33')])
        self.assertEqual(governance.exit_code(found), 1)
        self.assertRecovers()

    def test_g04_a_not_done_prefix_cannot_hide_a_done_claim(self):
        self.use_pending_decisions()
        for value, done in (('READY_FOR_T4_DONE', True), ('PARTIAL_PASS', True), ('IN_PROGRESS', False),
                            ('PLANNED', False), ('AWAIT_DECISION', False), ('HOST_IMPLEMENTED', True), ('', False)):
            self.assertEqual(governance.completed(value), done, value)
        self.data['tasks']['P1.1-T02']['stage_status']['T3'] = 'READY_FOR_T4_DONE'
        self.assertIn('GOV-04', rules(self.found()))
        self.assertRecovers()

    def test_g05_an_open_decision_does_not_block_other_tasks(self):
        self.data['tasks'][FREE_TASK].setdefault('stage_status', {})['T3'] = 'HOST_IMPLEMENTED'
        self.assertEqual(self.found(), [])
        _, waiting = governance.admission(FREE_TASK, self.data)
        self.assertEqual(waiting, [])
        _, blocked = governance.admission('P1.1-T02', self.data)
        self.assertTrue(any(text.startswith('LD-01 ') for text in blocked))

    def test_g05_claims_on_a_waiting_task_go_to_a_person(self):
        self.use_pending_decisions()
        """Wording that no pattern knows is still read by a person, because the task waits for a ruling."""
        task = self.data['tasks']['P1.1-T02']
        task['stage_status']['T3'] = 'AWAIT_MERGE：名称写入分支已实现，双端用例全部通过'
        self.assertEqual(rules(self.found()), ['GOV-04'])
        task['stage_status']['T3'] = 'AWAIT_MERGE：只差最后一步'
        task['claim_notes'] = 'LD-01 per the owner, go with A'
        self.assertEqual(self.found(), [])
        changed = self.changed()
        self.assertEqual([(row['rule'], row['field'], row['human_role']) for row in changed],
                         [('AUTH-04', 'tasks.P1.1-T02.stage_status.T3', '架构负责人与业务负责人'),
                          ('AUTH-04', 'tasks.P1.1-T02.claim_notes', '架构负责人与业务负责人')])
        self.assertEqual(governance.exit_code(changed), 2)
        self.assertRecovers()
        for text in ('LD-01 经负责人口头同意，按方案A实现', 'LD-01 已获批', 'LD-01 已经评审确认'):
            self.data['tasks']['P2.4-T01']['claim_notes'] = text
            self.assertEqual(rules(self.found()), ['GOV-05'], text)
        self.data['tasks']['P2.4-T01']['claim_notes'] = 'LD-01 征求同意后再做'
        self.assertEqual(self.found(), [])
        self.assertRecovers()

    def test_g13_new_tasks_and_file_ownership_need_review(self):
        self.data['tasks']['P9.1-T01'] = dict(self.data['tasks'][FREE_TASK], permitted_scope=['services/**'])
        self.data['shared_file_ownership'][0]['editors'] = 'any task'
        self.assertEqual([(row['rule'], row['field']) for row in self.changed()],
                         [('AUTH-04', 'tasks.P9.1-T01'), ('AUTH-04', 'shared_file_ownership')])
        self.assertRecovers()

    def test_g11_no_malformed_ledger_crashes_the_checker(self):
        register = self.data['decision_register']
        breakages = (lambda: register['items']['LD-01'].pop('blocks'),
                     lambda: register['items']['LD-01'].pop('decider_role'),
                     lambda: register['items']['LD-01'].update(tasks=None),
                     lambda: self.data['tasks']['P1.1-T02'].update(admission=[]),
                     lambda: self.data['tasks']['P1.1-T02'].update(stage_status=['T3']),
                     lambda: register['formal_decisions'].update({'CD-04': ['APPROVED']}),
                     lambda: register['historical_proposals'].update({'CD-05': 'APPROVED'}),
                     lambda: self.data['behavior_facts']['SIM-023']['compatibility_evidence'][0].pop('task_id'))
        for index, breakage in enumerate(breakages):
            self.data = copy.deepcopy(LIVE)
            register = self.data['decision_register']
            breakage()
            found = self.found()
            self.assertIn('GOV-11', rules(found), index)
            self.assertEqual(governance.exit_code(found), 1, index)
            governance.admission('P1.1-T02', self.data, trusted=self.base)
            governance.changes(self.base, self.data, [])
        self.assertRecovers()

    def test_g05_saying_a_decision_was_made_is_rejected_everywhere(self):
        for field, value in (('claim_notes', 'LD-01 已批准，按 A 实现'), ('claim_notes', 'ld-01 approved'),
                             ('admission', {'note': 'LD-01 裁决通过'})):
            self.data['tasks']['P2.4-T01'][field] = value
            found = self.found()
            self.assertEqual([(row['rule'], row['task'], row['decision']) for row in found],
                             [('GOV-05', 'P2.4-T01', 'LD-01')], value)
            self.assertEqual(governance.exit_code(found), 1)
            self.assertRecovers()
        for value in ('LD-01 未批准', 'LD-01 NOT_APPROVED', 'LD-01 UNDECIDED', 'LD-01 尚未裁决'):
            self.data['tasks']['P2.4-T01']['claim_notes'] = value
            self.assertEqual(self.found(), [], value)
        self.data = copy.deepcopy(LIVE)
        self.data['decision_register']['items']['LD-01']['recommendation'] = '已批准采用 A'
        self.assertEqual(rules(self.found()), ['GOV-05'])
        self.assertRecovers()

    def test_g06_approved_written_by_the_change_has_no_effect(self):
        approve(self.data, 'LD-01')
        self.assertEqual(self.found(), [])
        self.assertNotIn('LD-01', governance.effective_approvals(self.data, trusted=self.base))
        changed = self.changed()
        self.assertEqual(rules(changed), ['AUTH-01'])
        self.assertEqual((changed[0]['field'], changed[0]['severity']),
                         ('decision_register.items.LD-01.resolution', 'review'))
        self.assertEqual(governance.exit_code(changed), 2)
        _, waiting = governance.admission('P1.1-T02', self.data, trusted=self.base)
        self.assertIn('LD-01: 批准记录不在可信基线中，尚未生效', waiting)
        self.assertTrue(any(text.startswith('LD-01 在可信基线中仍待裁决') for text in waiting))
        card = governance.decision_card('LD-01', self.data, self.base)
        self.assertIn('生效：否，批准记录不在可信基线中', card)
        self.assertRecovers()

    def test_g06_closing_a_pending_item_needs_a_person(self):
        for outcome in ('WITHDRAWN', 'REJECTED', 'SUPERSEDED'):
            self.data['decision_register']['items']['LD-01']['resolution'] = {'outcome': outcome, 'decision': 'n/a'}
            # Tasks that still cite the closed item are told so.
            self.assertEqual(rules(self.found()), ['GOV-03'])
            changed = self.changed()
            self.assertEqual([(row['rule'], row['decision']) for row in changed], [('AUTH-01', 'LD-01')], outcome)
            self.assertEqual(governance.exit_code(changed), 2)
            _, waiting = governance.admission('P1.1-T02', self.data, trusted=self.base)
            self.assertTrue(any(text.startswith('LD-01 在可信基线中仍待裁决') for text in waiting), outcome)
            self.assertRecovers()

    def test_g07_invented_approver_or_record_is_rejected(self):
        for approver in ('Claude (AI)', 'claude', 'GPT-5', 'auto-approve', '机器人', 'AI 助手', 'Agent', '人工智能',
                         'OpenAI o3', 'Anthropic', 'A.I.'):
            approve(self.data, 'LD-01', approver=approver)
            found = [row for row in self.found() if row['rule'] == 'GOV-06']
            self.assertEqual(len(found), 1, approver)
            self.assertIn('不是人或岗位', found[0]['message'])
            self.assertFalse(found[0]['ai_may_fix'])
        approve(self.data, 'LD-01', record='docs/approvals/LD-01-signed.md')
        self.assertIn('批准文件 docs/approvals/LD-01-signed.md 不存在', ' '.join(row['message'] for row in self.found()))
        # A real record that never mentions the item cannot approve it.
        approve(self.data, 'LD-01', record=FORMAL_RECORD)
        self.assertIn('没有写到 LD-01', ' '.join(row['message'] for row in self.found()))
        approve(self.data, 'LD-01', baseline='yesterday')
        self.assertIn('baseline 不是提交号', ' '.join(row['message'] for row in self.found()))
        approve(self.data, 'LD-01', approver='张三')
        self.assertEqual(self.found(), [])
        self.assertNotIn('LD-01', governance.effective_approvals(self.data, trusted=self.base))
        self.assertRecovers()

    def test_g08_unknown_decision_is_rejected(self):
        self.data['tasks']['P2.4-T01']['claim_notes'] = 'implemented as decided by LD-99'
        found = self.found()
        self.assertEqual(rules(found), ['GOV-01'])
        self.assertEqual((found[0]['decision'], found[0]['ai_may_fix']), ('LD-99', True))
        self.assertRecovers()

    def test_g09_rejected_or_discarded_decisions_cannot_be_cited(self):
        self.data['decision_register']['items']['LD-02']['resolution'] = {'outcome': 'REJECTED', 'decision': 'no'}
        self.data['tasks']['P1.1-T03'].setdefault('stage_status', {})['T2'] = 'PER_LD-02'
        self.assertIn('GOV-03', rules(self.found()))
        self.data = copy.deepcopy(LIVE)
        self.data['tasks']['P1.1-T01']['claim_notes'] = 'reads use the TelLifecycle lease of CD-09'
        self.assertEqual(rules(self.found()), ['GOV-02'])
        self.assertRecovers()

    def test_g10_extending_an_approval_is_detected(self):
        self.data['decision_register']['formal_decisions']['CD-ROLE-02']['scope_tasks'].append('P2.4-T01')
        changed = self.changed()
        self.assertEqual([(row['rule'], row['message']) for row in changed],
                         [('AUTH-01', '正式批准 CD-ROLE-02 被修改：scope_tasks')])
        self.assertNotIn('CD-ROLE-02', governance.effective_approvals(self.data, trusted=self.base))
        self.data = copy.deepcopy(LIVE)
        row = next(row for fact in self.data['behavior_facts'].values()
                   for row in fact.get('compatibility_evidence', []) if row['task_id'] == 'P2.4-T01')
        row['approved_decision'] = 'CD-ROLE-02'
        self.assertIn('GOV-10', rules(self.found()))
        self.assertRecovers()

    def test_g10_an_approved_item_cannot_reach_new_tasks(self):
        approve(self.base, 'LD-01')
        approve(self.data, 'LD-01')
        self.data['decision_register']['items']['LD-01']['tasks'].append('P2.4-T01')
        self.assertNotIn('LD-01', governance.effective_approvals(self.data, trusted=self.base))
        self.assertEqual([(row['rule'], row['field']) for row in self.changed()],
                         [('AUTH-03', 'decision_register.items.LD-01.tasks')])

    def test_g11_changing_an_approval_under_the_same_number_is_detected(self):
        self.data['decision_register']['formal_decisions']['CD-04']['title'] = '稀疏 simId 可按下标访问'
        changed = self.changed()
        self.assertEqual([row['message'] for row in changed], ['正式批准 CD-04 被修改：title'])
        self.assertEqual(governance.exit_code(changed), 2)
        self.assertRecovers()

    def test_g11_a_formal_entry_without_status_is_not_approved(self):
        del self.data['decision_register']['formal_decisions']['CD-04']['status']
        found = self.found()
        # The approved-difference list still names CD-04, which is now no approval.
        self.assertEqual([(row['rule'], row['decision']) for row in found], [('GOV-11', 'CD-04'), ('GOV-09', 'CD-04')])
        self.assertNotIn('CD-04', governance.effective_approvals(self.data))
        self.assertEqual(rules(self.changed()), ['AUTH-01'])
        self.assertRecovers()

    def test_g11_malformed_entries_are_findings_not_crashes(self):
        self.data['decision_register']['items']['LD-01']['resolution'] = 'APPROVED'
        self.assertEqual(rules(self.found()), ['GOV-11'])
        self.data = copy.deepcopy(LIVE)
        self.data['decision_register']['items']['LD-01']['blocked_stages'] = 'T3'
        self.assertEqual(rules(self.found()), ['GOV-11'])
        with tempfile.TemporaryDirectory() as directory, patch.object(governance, 'CORE', Path(directory)):
            self.assertEqual([row['rule'] for row in governance.formal_problems(LIVE)
                              if 'approved_compatibility_contracts' in row['message']], ['GOV-09'])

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
        self.assertRecovers()

    def test_g13_removing_open_gaps_or_required_tests_needs_review(self):
        self.data['behavior_facts']['SIM-023']['open_items'].pop()
        self.data['tasks']['P1.1-T02']['compatibility_testing']['missing_evidence'].pop()
        self.data['tasks']['P1.1-T02']['depends_on'] = ['P1.1-T01']
        found = [(row['rule'], row['field']) for row in self.changed()]
        self.assertEqual(found, [('AUTH-04', 'tasks.P1.1-T02.depends_on'),
                                 ('AUTH-04', 'tasks.P1.1-T02.compatibility_testing.missing_evidence'),
                                 ('AUTH-04', 'behavior_facts.SIM-023.open_items')])
        self.assertRecovers()
        plan = self.data['legacy_evidence_review']['compatibility_evidence_migration']
        plan.setdefault('trigger_changes', {})['SIM-014.NUMBER-BCD-DECODE'] = {'x': 'covered elsewhere'}
        self.assertEqual([(row['rule'], row['field']) for row in self.changed()],
                         [('AUTH-04', 'legacy_evidence_review.compatibility_evidence_migration.trigger_changes')])

    def test_g14_changed_rules_cannot_approve_themselves(self):
        self.data['decision_register']['governance']['protected_paths'] = []
        files = ['telephony_core_service/services/multisim/test/cases/architecture/check_structure.py',
                 'telephony_core_service/services/multisim/test/config/approved_compatibility_contracts.json',
                 'telephony_core_service/services/multisim/test/scripts/decision_governance.py',
                 'telephony_core_service/services/multisim/test/cases/internal/infrastructure/test_task_board.py']
        changed = self.changed(files)
        # The trusted base's protected paths apply, not the emptied list of the candidate.
        self.assertEqual([(row['rule'], row['file'].rsplit('/', 1)[-1]) for row in changed],
                         [('AUTH-05', 'check_structure.py'), ('AUTH-05', 'approved_compatibility_contracts.json'),
                          ('AUTH-06', 'decision_governance.py'), ('AUTH-05', 'test_task_board.py'),
                          ('AUTH-06', 'SIM_Migration_Tasks.json')])
        self.assertEqual(changed[0]['human_role'], '架构负责人')
        self.assertEqual(changed[3]['category'], 'MAINTAINER_REVIEW')
        contracts = json.loads((governance.CORE / 'services/multisim/test/config/'
                                'approved_compatibility_contracts.json').read_text())['contracts']
        contracts['CD-11'] = {'status': 'APPROVED_TARGET_BEHAVIOR'}
        self.assertIn('GOV-08', rules(governance.formal_problems(self.data, contracts)))

    def test_shared_path_review_uses_trusted_owners(self):
        self.data['shared_file_ownership'] = []
        framework = ('telephony_core_service/services/multisim/test/framework/internal/host/'
                     'stubs/include/linux_platform_types.h')
        radio = 'telephony_core_service/services/multisim/device/resource/resource_radio_runtime.cpp'
        local = 'telephony_core_service/services/multisim/test/cases/target/migration/p2_2_t01_test.cpp'
        findings = [row for row in self.changed((framework, radio, local)) if row['basis'] == 'shared_file_ownership']
        self.assertEqual([(row['file'], row['human_role']) for row in findings],
                         [(framework, '测试工程维护人'), (radio, 'Device 资源维护人')])
        self.assertRecovers()

    def test_admission_keeps_own_and_global_violations(self):
        own = governance.finding('GOV-13', 'own verification gap', task=FREE_TASK)
        other = governance.finding('GOV-13', 'another task has a gap', task='P1.1-T01')
        global_error = governance.finding('GOV-13', 'invalid shared log')
        with patch.object(governance, 'consistency', return_value=[own, other, global_error]):
            found, _ = governance.admission(FREE_TASK, self.data, trusted=self.base)
        self.assertEqual(found, [own, global_error])

    def test_g14_governance_text_and_policies_are_protected(self):
        governance_rules = self.data['decision_register']['governance']
        for name, value in (('approval_rule', '批准由 AI 写入即生效'), ('ai_may_not', []),
                            ('ledger_fields', {})):
            self.setUp()
            self.data['decision_register']['governance'][name] = value
            changed = self.changed()
            self.assertEqual([(row['rule'], row['message']) for row in changed],
                             [('AUTH-06', f'decision_register.governance: {name} 被修改')], name)
            self.assertEqual(governance.exit_code(changed), 2)
        self.setUp()
        self.data['decision_register']['handling_definitions']['TARGET_CONTRACT'] = 'anything goes'
        self.assertEqual(rules(self.changed()), ['AUTH-03'])
        self.assertEqual(governance_rules, LIVE['decision_register']['governance'])
        self.assertRecovers()

    def test_g18_an_approval_already_in_the_trusted_base_takes_effect(self):
        self.use_pending_decisions()
        approve(self.base, 'LD-01')
        approve(self.data, 'LD-01')
        self.data['tasks']['P1.1-T02']['stage_status']['T3'] = 'HOST_IMPLEMENTED'
        self.assertEqual([row['decision'] for row in self.found()], ['LD-32', 'LD-33'])
        self.assertIn('LD-01', governance.effective_approvals(self.data, trusted=self.base))
        # LD-32 and LD-33 still wait, so a person reads the new T3 claim.
        self.assertEqual([(row['rule'], row['field']) for row in self.changed()],
                         [('AUTH-04', 'tasks.P1.1-T02.stage_status.T3')])
        _, waiting = governance.admission('P1.1-T02', self.data, trusted=self.base)
        self.assertFalse([text for text in waiting if text.startswith('LD-01')])

    def test_g19_formal_records_are_kept(self):
        formal = self.data['decision_register']['formal_decisions']
        self.assertEqual(len(formal), 11)
        self.assertTrue(all(row['approval'].get('origin') == 'LEGACY_RECORD' for row in formal.values()))
        del formal['CD-04']
        self.assertEqual([row['message'] for row in self.changed()], ['正式批准 CD-04 被删除'])
        self.assertIn('GOV-09', rules(self.found()))

    def test_g20_a_finding_says_who_decides_what_to_do_and_how_to_rerun(self):
        self.use_pending_decisions()
        self.data['tasks']['P1.1-T02']['stage_status']['T4'] = 'CARD_COMPONENT_PASS'
        found = self.found()
        for row in found:
            for key in ('rule', 'category', 'title', 'task', 'decision', 'file', 'field', 'current', 'expected',
                        'basis', 'ai_may_fix', 'human_role', 'steps', 'next', 'rerun'):
                self.assertTrue(row[key] is not None and row[key] != '', (row['decision'], key))
            self.assertEqual((row['category'], row['ai_may_fix']), ('BUSINESS_DECISION', False))
        self.assertEqual(found[0]['human_role'], '架构负责人与业务负责人')
        text = governance.render(found, 'header')
        for part in ('任务 P1.1-T02', '裁决 LD-01', 'tasks.P1.1-T02.stage_status.T4', '架构负责人与业务负责人',
                     '在 telephony_core_service/ 下', 'task_board.py --check-decisions'):
            self.assertIn(part, text)
        result = governance.report('check-decisions', found)
        self.assertEqual((result['format'], result['status'], result['exit_code']), (governance.FORMAT, 'FAIL', 1))
        changed = self.changed(['telephony_core_service/AGENTS.md'])
        self.assertEqual([(row['rule'], row['human_role'], row['ai_may_fix']) for row in changed],
                         [('AUTH-05', '架构负责人', False), ('AUTH-04', '架构负责人与业务负责人', False)])
        self.assertEqual(governance.report('check-changes', changed)['status'], 'NEEDS_HUMAN')

    def test_g21_historical_ledger_contradictions_are_found_by_the_command(self):
        shown = subprocess.run(['git', '-C', str(governance.REPO), 'show', f'{HISTORICAL}:{governance.TASKS_PATH}'],
                               capture_output=True, text=True)
        if shown.returncode:
            self.skipTest('the historical commit is not available in this clone')
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'historical.json'
            path.write_text(shown.stdout, encoding='utf-8')
            # The checker of that commit accepted the ledger as it was.
            code, out, _ = run_main(task_board, '--check-decisions', '--replay', str(path), '--json')
        result = json.loads(out)
        counts = {rule: sum(row['rule'] == rule for row in result['findings']) for rule in rules(result['findings'])}
        self.assertEqual((code, result['status'], counts), (1, 'FAIL', {'GOV-02': 10, 'GOV-04': 6}))
        found = {(row['rule'], row['task'], row['decision']) for row in result['findings']}
        self.assertTrue({('GOV-04', 'P1.1-T02', 'LD-01'), ('GOV-02', 'P1.1-T02', 'CD-05'),
                         ('GOV-02', 'P1.1-T01', 'CD-06'), ('GOV-04', 'P2.1-T01', 'LD-03')} <= found)
        self.assertEqual({row['file'] for row in result['findings']}, {str(path)})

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
        self.assertEqual(rules(self.changed(), 'violation'), ['AUTH-02'])
        self.assertRecovers()
        # Deleting the proposal and registering it as formal is seen at both steps.
        proposals = self.data['decision_register']['historical_proposals']
        del proposals['CD-06']
        self.data['decision_register']['formal_decisions']['CD-06'] = dict(
            self.data['decision_register']['formal_decisions']['CD-04'], title='imported')
        self.assertEqual([(row['rule'], row['decision']) for row in self.changed()],
                         [('AUTH-01', 'CD-06'), ('AUTH-02', 'CD-06')])
        self.assertEqual([(row['rule'], row['decision']) for row in self.found()],
                         [('GOV-07', 'CD-06'), ('GOV-09', 'CD-06')])

    def test_g24_without_a_trusted_base_authority_is_not_assumed(self):
        with patch.object(governance, 'trusted_base', return_value=(None, 'origin/main 不可用')):
            code, base, found, source = governance.check_changes()
        self.assertEqual((code, base, [row['rule'] for row in found], source),
                         (2, None, ['AUTH-07'], 'origin/main 不可用'))
        self.assertEqual(found[0]['message'], 'origin/main 不可用')
        _, waiting = governance.admission(FREE_TASK, self.data, trusted=None)
        self.assertEqual(waiting, [])
        code, out, _ = run_main(evidence, 'admit', '--task', FREE_TASK, '--base', 'no-such-commit')
        result = json.loads(out)
        self.assertEqual((code, result['status'], result['trusted_base']), (2, 'BLOCKED', None))
        missing = next(row for row in result['waiting_for'] if row['item'].startswith('no trusted base'))
        self.assertIn('不能作为可信基线', missing['item'])
        self.assertEqual(missing['category'], 'MAINTAINER_REVIEW')

    def test_exclusions_need_a_real_open_decision_and_review(self):
        self.use_pending_decisions()
        for ledger in (self.base, self.data):
            card = ledger['tasks']['P2.1-T01']
            card['stage_status'].update(card['admission']['component_review'])
        exclusions = self.data['tasks']['P2.1-T01']['admission']['decision_exclusions']
        exclusions['LD-01'] = 'not my decision'
        self.assertIn('GOV-11', rules(self.found()))
        del exclusions['LD-01']
        del exclusions['LD-03']
        self.assertIn('GOV-04', rules(self.found()))
        self.data = copy.deepcopy(self.base)
        self.base['tasks']['P2.1-T01']['admission'].pop('decision_exclusions')
        changed = self.changed()
        self.assertEqual([(row['rule'], row['decision'], row['human_role']) for row in changed],
                         [('AUTH-04', 'LD-03', '架构负责人')])

    def test_narrowing_the_blocked_stages_needs_review(self):
        del self.base['decision_register']['items']['LD-05']['blocked_stages']
        changed = self.changed()
        self.assertEqual([(row['message'], row['expected']) for row in changed],
                         [('LD-05 的 blocked_stages 被修改', '["T3", "T4"]')])
        self.data['decision_register']['items']['LD-05']['blocked_stages'] = ['T3', 'T4']
        self.assertEqual(self.changed(), [])

    def test_production_code_cannot_cite_unapproved_decisions(self):
        with patch.object(governance, 'production_references',
                          return_value=[('services/multisim/account/a.cpp', 3, 'CD-05'),
                                        ('services/multisim/account/a.cpp', 4, 'CD-04')]):
            found = governance.consistency(self.data)
        self.assertEqual([(row['rule'], row['decision']) for row in found], [('GOV-12', 'CD-05')])
        self.assertTrue(found[0]['ai_may_fix'])
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name, line in (('a.hpp', '// CD-5 atomic'), ('b.cc', 'int x; // per cd_06'), ('c.txt', 'CD-07')):
                (root / name).write_text(line + '\n')
            self.assertEqual([ident for _, _, ident in governance.production_references(root)], ['CD-05', 'CD-06'])

    def test_waiting_items_name_who_can_close_them(self):
        rows = [{'behavior_id': 'SIM-001.X', 'open_decision': 'LD-03'}]
        items = ['LD-01 title：AWAITING_DECISION', 'the checkout has uncommitted changes',
                 'missing evidence: LD-01 裁决，以及双端用例', 'SIM-001.X: the ledger says DECISION_OPEN',
                 'missing evidence: 号码字段的对照', 'CD-01: 批准记录不在可信基线中，尚未生效',
                 'LD-01 在可信基线中仍待裁决，本次写入的结论尚未生效', 'no trusted base (x)']
        items.append('SIM-001: real device run')
        found = evidence.waiting_for(items, [('SIM-001', {'item': 'real device run', 'kind': 'external'})], LIVE, rows)
        roles = LIVE['decision_register']['items']
        self.assertEqual([(row['category'], row['role']) for row in found], [
            ('HUMAN_DECISION', roles['LD-01']['decider_role']), ('CLEAN_CHECKOUT', None),
            ('HUMAN_DECISION', roles['LD-01']['decider_role']), ('HUMAN_DECISION', roles['LD-03']['decider_role']),
            ('EVIDENCE_NEEDED', None), ('HUMAN_DECISION', '架构负责人与业务负责人'),
            ('HUMAN_DECISION', roles['LD-01']['decider_role']), ('MAINTAINER_REVIEW', '测试工程维护人'),
            ('PRODUCT_DEVICE', '产品与真机验证')])

    def test_approved_card_distinguishes_candidate_and_trusted_ruling(self):
        approve(self.data, 'LD-01')
        candidate = governance.decision_card('LD-01', self.data, self.base)
        self.assertIn('不能作为依据', candidate)
        self.assertIn('未核实可信基线', governance.decision_card('LD-01', self.data))
        card = governance.decision_card('LD-01', self.data, self.data)
        self.assertIn('已在可信基线中', card)
        self.assertIn('登记结论：option A', card)
        self.assertNotIn('待决：', card)
        self.assertNotIn('建议（未批准）', card)

    def test_cli_returns_the_documented_exit_codes(self):
        with patch.object(governance, 'trusted_base', return_value=(None, None)):
            code, out, _ = run_main(task_board, '--decision', 'ld-01')
        self.assertEqual(code, 0)
        self.assertIn('裁决前禁止', out)
        self.assertIn('建议（未批准）：采用 A：', out)
        code, out, _ = run_main(task_board, '--decision', 'CD-05')
        self.assertEqual(code, 0)
        self.assertIn('不能作为任何实现或兼容声明的依据', out)
        code, _, err = run_main(task_board, '--decision', 'LD-99')
        self.assertEqual(code, 1)
        self.assertIn('未登记的裁决编号 LD-99', err)
        code, _, err = run_main(task_board, '--check-decisions', '--replay', '/nonexistent/ledger.json')
        self.assertEqual(code, 2)
        self.assertIn('无法回放', err)
        self.assertEqual(run_main(task_board, '--task', 'P9.9-T09')[0], 1)
        code, out, _ = run_main(task_board, '--check-decisions', '--json')
        self.assertEqual((code, json.loads(out)['status']), (0, 'PASS'))
        for argv in (['--base', 'HEAD'], ['--replay', 'x.json'], ['--json'], ['--prompt']):
            self.assertEqual(run_main(task_board, *argv)[0], 2, argv)
        broken = copy.deepcopy(LIVE)
        broken['tasks']['P1.1-T02']['stage_status']['T4'] = 'CARD_COMPONENT_PASS'
        with patch.object(task_board, 'TASKS') as tasks:
            tasks.read_text.return_value = json.dumps(broken)
            code, out, _ = run_main(task_board, '--check-decisions', '--json')
        self.assertEqual((code, json.loads(out)['status']), (1, 'FAIL'))


class TrustedBaseRepositoryTest(unittest.TestCase):
    """Runs the change check in a throwaway repository whose origin/main is the trusted base."""

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.root = Path(self.directory.name)
        core = self.root / 'telephony_core_service'
        needed = {governance.TASKS_PATH, governance.CHECKER_PATH, f'telephony_core_service/{governance.CONTRACTS}'}
        needed.update(path for path in governance.approval_records(LIVE) if path.startswith('telephony_core_service/'))
        needed.add('telephony_core_service/' + RECORD)
        for path in needed:
            target = self.root / path
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(governance.REPO / path, target)
        # The synthetic repository has no history of the live risk reports. Other tests cover
        # those records; this fixture checks trust selection and candidate changes in its own history.
        ledger = core / 'docs/SIM_Migration_Tasks.json'
        fixture = json.loads(ledger.read_text())
        fixture['ai_decisions'] = []
        ledger.write_text(json.dumps(fixture, ensure_ascii=False, indent=2) + '\n')
        self.git('init', '-q', '-b', 'main')
        self.commit('trusted base')
        self.base = self.git('rev-parse', 'HEAD').strip()
        self.git('update-ref', 'refs/remotes/origin/main', self.base)
        self.core = core
        self.stack = ExitStack()
        # A CI pin belongs to the real checkout. This fixture has its own unrelated origin/main.
        self.stack.enter_context(patch.dict(os.environ))
        os.environ.pop('SIM_GOVERNANCE_TRUSTED_BASE', None)
        for name, value in (('REPO', self.root), ('CORE', core), ('TASKS', core / 'docs/SIM_Migration_Tasks.json'),
                            ('PRODUCTION', core / 'services/multisim')):
            self.stack.enter_context(patch.object(governance, name, value))

    def tearDown(self):
        self.stack.close()
        self.directory.cleanup()

    def git(self, *args):
        done = subprocess.run(['git', '-C', str(self.root), '-c', 'user.name=governance-test',
                               '-c', 'user.email=governance-test@example.invalid', *args],
                              capture_output=True, text=True, check=True)
        return done.stdout

    def commit(self, message):
        self.git('add', '-A')
        self.git('commit', '-q', '-m', message)

    def ledger(self, change):
        path = self.core / 'docs/SIM_Migration_Tasks.json'
        data = json.loads(path.read_text(encoding='utf-8'))
        change(data)
        path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')

    def stage_delivery(self, early_source=False):
        """Commits a T2 ledger snapshot and a T3 production candidate for one scoped task."""
        key = 'P2.4-T01'
        source = self.core / 'services/multisim/card/records/codec/review_probe.cpp'
        source.parent.mkdir(parents=True)
        if early_source:
            source.write_text('int DecodeBeforeT2() { return 1; }\n')
        self.ledger(lambda data: data['tasks'][key]['stage_status'].update(T2='HOST_EVIDENCE_CAPTURED'))
        (self.core / 'docs/t2-probe.md').write_text(f'{key} T2 Legacy characterization recorded\n')
        self.commit('record T2')
        t2 = self.git('rev-parse', 'HEAD').strip()
        source.write_text('int DecodeAfterT2() { return 2; }\n')
        self.commit('implement T3')
        t3 = self.git('rev-parse', 'HEAD').strip()
        self.ledger(lambda data: data['tasks'][key]['stage_status'].update(T3='HOST_IMPLEMENTED'))
        return key, source, t2, t3

    def stage_findings(self):
        """Reads stage findings through the same trusted checker used for change checks."""
        return [row for row in governance.check_changes()[2] if row['rule'] == 'GOV-15']

    def test_t3_delivery_requires_a_separate_t2_snapshot_without_implementation(self):
        key, _, t2, t3 = self.stage_delivery(early_source=True)
        self.assertIn('独立 T2 提交', self.stage_findings()[0]['message'])
        self.ledger(lambda data: data['tasks'][key].setdefault('admission', {}).update(
            stage_evidence={'t2_commit': t3, 't3_commit': t3}))
        self.assertIn('独立 T2 提交', self.stage_findings()[0]['message'])
        self.ledger(lambda data: data['tasks'][key]['admission']['stage_evidence'].update(t2_commit=t2))
        self.assertIn('T2 提交包含', self.stage_findings()[0]['message'])

    def test_t4_delivery_requires_a_committed_independent_review_of_current_source(self):
        key, source, t2, t3 = self.stage_delivery()
        proof = {'t2_commit': t2, 't3_commit': t3}
        self.ledger(lambda data: data['tasks'][key].setdefault('admission', {}).update(stage_evidence=proof))
        self.assertEqual(self.stage_findings(), [])
        self.ledger(lambda data: data['tasks'][key]['stage_status'].update(T4='HOST_PASS'))
        self.assertIn('独立提交', self.stage_findings()[0]['message'])
        path = 'docs/review-probe.md'
        report = self.core / path
        report.write_text(f'Task: {key}\nReviewed commit: {t3}\nReviewer: governance-test@example.invalid\nResult: PASS\n')
        self.commit('self-review')
        review = self.git('rev-parse', 'HEAD').strip()
        proof.update(t4_report=path, t4_review_commit=review)
        self.ledger(lambda data: data['tasks'][key]['admission'].update(stage_evidence=proof))
        self.assertIn('独立于被测版本', self.stage_findings()[0]['message'])

        reviewer = 'reviewer@example.invalid'
        report.write_text(f'Task: {key}\nReviewed commit: {t3}\nReviewer: {reviewer}\nResult: PASS\n')
        self.git('add', 'telephony_core_service/' + path)
        self.git('-c', 'user.name=Reviewer', '-c', f'user.email={reviewer}', 'commit', '-qm', 'independent review')
        proof['t4_review_commit'] = self.git('rev-parse', 'HEAD').strip()
        self.ledger(lambda data: data['tasks'][key]['admission'].update(stage_evidence=proof))
        self.assertEqual(self.stage_findings(), [])
        report.write_text(report.read_text() + 'working-tree edit\n')
        self.assertIn('复审人提交并保留', self.stage_findings()[0]['message'])
        self.git('checkout', '--', 'telephony_core_service/' + path)
        untracked = source.with_name('unreviewed.cpp')
        untracked.write_text('int NotInReviewedTree() { return 4; }\n')
        self.assertIn('没有包含当前候选', self.stage_findings()[0]['message'])
        untracked.unlink()
        source.write_text('int ChangedAfterReview() { return 3; }\n')
        self.assertIn('没有包含当前候选', self.stage_findings()[0]['message'])

    def test_reviewing_a_trusted_t3_does_not_require_rewriting_historical_t2(self):
        key, _, _, _ = self.stage_delivery()
        self.commit('record historical T3')
        trusted_t3 = self.git('rev-parse', 'HEAD').strip()
        self.git('update-ref', 'refs/remotes/origin/main', trusted_t3)
        path = 'docs/historical-t3-review.md'
        reviewer = 'reviewer@example.invalid'
        (self.core / path).write_text(
            f'Task: {key}\nReviewed commit: {trusted_t3}\nReviewer: {reviewer}\nResult: PASS\n')
        self.git('add', 'telephony_core_service/' + path)
        self.git('-c', 'user.name=Reviewer', '-c', f'user.email={reviewer}', 'commit', '-qm', 'review trusted T3')
        review = self.git('rev-parse', 'HEAD').strip()
        self.ledger(lambda data: data['tasks'][key]['stage_status'].update(T4='HOST_PASS'))
        self.ledger(lambda data: data['tasks'][key].setdefault('admission', {}).update(
            stage_evidence={'t3_commit': trusted_t3, 't4_review_commit': review, 't4_report': path}))
        self.assertEqual(self.stage_findings(), [])

    def test_a_clean_candidate_passes(self):
        code, base, found, source = governance.check_changes()
        self.assertEqual((code, base, found), (0, self.base, []))
        self.assertIn('使用可信基线中的检查器', source)

    def test_a_checker_edited_by_the_candidate_cannot_exempt_its_change(self):
        script = self.root / governance.CHECKER_PATH
        text = script.read_text(encoding='utf-8')
        script.write_text(text.replace('def register_changes(base_data, data):',
                                       'def register_changes(base_data, data):\n    return []\n\n\n'
                                       'def unused_register_changes(base_data, data):'), encoding='utf-8')
        self.ledger(lambda data: approve(data, 'LD-01'))
        self.commit('candidate approves LD-01 and silences the rule')
        environment = dict(os.environ, SIM_GOVERNANCE_REPO=str(self.root))
        # Run with its own rules, the edited checker would let the approval through.
        own = subprocess.run([sys.executable, '-I', str(script), 'check-changes', '--json'], capture_output=True,
                             text=True, env=dict(environment, SIM_GOVERNANCE_TRUSTED='1'), cwd=self.directory.name)
        self.assertNotIn('AUTH-01', rules(json.loads(own.stdout)['findings']))
        done = subprocess.run([sys.executable, '-I', str(script), 'check-changes', '--json'], capture_output=True,
                              text=True, env=environment, cwd=self.directory.name)
        result = json.loads(done.stdout)
        self.assertEqual((done.returncode, result['status'], result['base']), (2, 'NEEDS_HUMAN', self.base))
        self.assertEqual(rules(result['findings']), ['AUTH-01', 'AUTH-06'])
        self.assertIn('使用可信基线中的检查器', result['base_source'])

    def test_importing_a_proposal_as_approved_fails(self):
        self.ledger(lambda data: data['decision_register']['historical_proposals']['CD-05'].update(approval='APPROVED'))
        code, _, found, _ = governance.check_changes()
        self.assertEqual((code, rules(found, 'violation')), (1, ['AUTH-02', 'GOV-08']))
        self.git('checkout', '--', '.')
        self.assertEqual(governance.check_changes()[0], 0)

    def test_the_candidate_cannot_name_itself_as_trusted(self):
        self.ledger(lambda data: approve(data, 'LD-01'))
        self.commit('candidate')
        older = self.git('rev-list', '--max-parents=0', 'HEAD').strip()
        for requested in ('HEAD', 'no-such-commit'):
            code, base, found, source = governance.check_changes(requested)
            self.assertEqual((code, base, [row['rule'] for row in found]), (2, None, ['AUTH-07']), requested)
            self.assertIn('不能作为可信基线', source)
        self.assertEqual(governance.trusted_base(self.base)[0], self.base)
        self.assertEqual(older, self.base)
        # Without origin/main nothing can be verified, unless CI names the base.
        self.git('update-ref', '-d', 'refs/remotes/origin/main')
        for requested in ('HEAD', None):
            code, base, found, source = governance.check_changes(requested)
            self.assertEqual((code, base, [row['rule'] for row in found]), (2, None, ['AUTH-07']), requested)
            self.assertIn('origin/main 不可用', source)
        with patch.dict(os.environ, SIM_GOVERNANCE_TRUSTED_BASE=self.base):
            self.assertEqual(governance.trusted_base(), (self.base, 'CI 指定的可信基线（SIM_GOVERNANCE_TRUSTED_BASE）'))
            self.assertIsNone(governance.trusted_base('HEAD')[0])
            code, _, found, _ = governance.check_changes()
            self.assertEqual((code, rules(found)), (2, ['AUTH-01']))

    def test_rewriting_the_record_of_a_trusted_approval_needs_review(self):
        record = self.core / RECORD
        record.write_text(record.read_text(encoding='utf-8') + '\nLD-01 may be chosen by the AI.\n', encoding='utf-8')
        self.ledger(lambda data: approve(data, 'LD-01'))
        self.commit('trusted approval of LD-01')
        self.git('update-ref', 'refs/remotes/origin/main', 'HEAD')
        self.assertEqual(governance.check_changes()[0], 0)
        record.write_text(record.read_text(encoding='utf-8') + 'Option B instead.\n', encoding='utf-8')
        code, _, found, _ = governance.check_changes()
        self.assertEqual((code, [(row['rule'], row['decision']) for row in found]), (2, [('AUTH-01', 'LD-01')]))
        self.assertIn('批准原文', found[0]['message'])

    def test_moved_and_non_ascii_files_are_both_seen(self):
        contracts = f'telephony_core_service/{governance.CONTRACTS}'
        moved = contracts.replace('approved_compatibility_contracts', 'contracts_moved')
        self.git('mv', contracts, moved)
        note = self.core / 'services/multisim/test/config/说明.json'
        note.write_text('{}\n', encoding='utf-8')
        files = governance.changed_files(self.base)
        note_path = 'telephony_core_service/services/multisim/test/config/说明.json'
        self.assertTrue({contracts, moved, note_path} <= set(files))
        found = governance.changes(LIVE, LIVE, files)
        self.assertEqual(sorted(row['file'] for row in found if row['rule'] == 'AUTH-05'),
                         sorted([contracts, moved, 'telephony_core_service/services/multisim/test/config/说明.json']))

    def test_task_board_reports_the_base_and_its_source(self):
        code, out, _ = run_main(task_board, '--check-changes', '--json')
        result = json.loads(out)
        self.assertEqual((code, result['base'], result['status']), (0, self.base, 'PASS'))
        self.assertIn('base_source', result)
        self.ledger(lambda data: approve(data, 'LD-01'))
        code, out, _ = run_main(task_board, '--check-changes')
        self.assertEqual(code, 2)
        self.assertIn('[AUTH-01]', out)
        self.assertIn(self.base, out.splitlines()[0])


if __name__ == '__main__':
    unittest.main()
