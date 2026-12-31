"""Independent fixtures for delegated choices, record history and the two engineering permissions."""
import copy
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'scripts'))
import behavior_evidence as evidence
import decision_governance as gov
import task_board as board


class DelegationTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.base = json.loads(board.TASKS.read_text(encoding='utf-8'))
        cls.base['ai_decisions'] = []
        cls.base['legacy_test_claims'] = []
        # Exercise the protocol even when the real migration task has subsequently finished.
        for key in ('LD-34', 'LD-01', 'LD-27', 'LD-28', 'LD-33', 'LD-05', 'LD-11', 'LD-15'):
            cls.base['decision_register']['items'][key].update(handling='DECISION_REQUIRED', resolution=None)
        cls.base['decision_register']['items']['LD-16'].update(
            handling='NEEDS_TEST', resolution=None, blocked_stages=['T3', 'T4'])
        cls.base['tasks']['P2.4-T01'].update(stage_status={}, status='T1_T2_READY')
        cls.base['tasks']['P2.1-T01'].update(
            status='T1_T2_READY', depends_on=[], admission={'t3_done_scope': 'fixture',
            'decision_exclusions': {'LD-03': 'not tested'}, 'component_review': {
                'T3': 'CARD_OWNER_FIX_VERIFIED', 'T4': 'CARD_COMPONENT_PASS; PUBLIC_API_AND_PRODUCT_NOT_RUN'}},
            stage_status={'T3': 'PARTIAL_CARD_COMPONENT_ONLY', 'T4': 'PARTIAL_CARD_COMPONENT_ONLY'})

    def setUp(self):
        self.data = copy.deepcopy(self.base)
        self.policy = gov.delegation(self.data)
        self.event = dict.fromkeys(gov.EVENT_FIELDS, 'sample observation')
        self.event.update(id='example-1', task='P2.4-T01', rule='LD-34', version=self.policy['version'],
                          date='2026-12-19', state='PLANNED', previous=None, commit=None)

    def test_compatibility_before_business_change(self):
        self.assertTrue(gov.delegated(self.data, 'LD-06'))
        self.assertFalse(gov.delegated(self.data, 'LD-11'))
        self.assertNotIn('LD-34', gov.effective_approvals(self.data, self.base))

    def test_card_distinguishes_authority_from_archived_question(self):
        card = gov.decision_card('LD-34', self.data, self.base)
        self.assertIn('当前执行：L2', card)
        self.assertNotIn('阻塞：', card)
        self.assertNotIn('LD-34 卡内编码字段的 Legacy 未定义输入（DECISION_REQUIRED）',
                         board.task_card('P2.4-T01', self.data))
        self.assertNotIn('当前执行：L2', gov.decision_card('LD-34', self.data))
        self.assertIn('阻塞：', gov.decision_card('LD-11', self.data, self.base))

    def test_risk_is_not_human_wait(self):
        failures, waits = gov.admission('P2.4-T01', self.data, self.base)
        self.assertFalse(any(row['task'] == 'P2.4-T01' for row in failures))
        self.assertTrue(any(text.startswith('AI_EVIDENCE') and 'LD-34' in text for text in waits))
        self.assertFalse(any(text.startswith('LD-34 ') for text in waits))

    def test_completion_without_record_and_generic_substitution(self):
        self.data['tasks']['P2.4-T01']['stage_status']['T3'] = 'HOST_IMPLEMENTED'
        self.data['ai_decisions'] = [dict(self.event, rule='LOCAL')]
        found = gov.consistency(self.data, sources=False)
        self.assertTrue(any(row['decision'] == 'LD-34' and row['rule'] == 'GOV-13' for row in found))

    def test_record_cannot_be_an_approval_or_a_waiver(self):
        for change in (dict(rule='LD-01'), dict(task='P4.3-T01'), dict(approval='APPROVED'),
                       dict(state='APPROVED'), dict(basis='已批准'), dict(counterexample=' '),
                       dict(risk='TODO'), dict(date='invalid'), dict(rollback=''), dict(version='invented')):
            self.data['ai_decisions'] = [dict(self.event, **change)]
            self.assertTrue(gov.risk_log(self.data)[0], change)

    def test_history_and_reopen(self):
        self.data['ai_decisions'] = [self.event]
        other = copy.deepcopy(self.data)
        other['ai_decisions'][0]['risk'] = 'rewrite'
        self.assertTrue(gov.log_changes(self.data, other))
        other['ai_decisions'] = []
        self.assertTrue(gov.log_changes(self.data, other))
        event = dict(self.event, id='example-2', state='REOPENED', previous='example-1')
        self.data['ai_decisions'].append(event)
        errors, log = gov.risk_log(self.data)
        self.assertEqual(errors, [])
        self.assertIn('LD-34', list(gov.risk_gaps(self.data, 'P2.4-T01', log)))
        self.assertIn('example-2', board.render_risks(self.data))
        event['previous'] = None
        self.assertTrue(gov.risk_log(self.data)[0])

    def test_candidate_policy_cannot_release_itself(self):
        self.policy['routes']['LD-01']['scope'] = 'unbounded'
        self.assertFalse(gov.same_authority(self.data, self.base, 'LD-01'))
        errors, waits = gov.admission('P1.1-T02', self.data, self.base)
        self.assertTrue(any(text.startswith('LD-01 ') for text in waits))
        self.assertIn('GOV-13', [r['rule'] for r in errors])
        self.policy['version'] += '.2'
        self.data['ai_decisions'].append(dict(self.event, version=self.policy['version']))
        self.assertTrue(gov.log_changes(self.base, self.data))

    def test_partial_work_keeps_external_choice_open(self):
        self.data['ai_decisions'].append(dict(self.event, rule='LD-05', task='P3.5-T02'))
        self.assertFalse(gov.risk_log(self.data)[0])
        self.assertFalse(gov.delegated(self.data, 'LD-05'))
        self.assertIn('阻塞：', gov.decision_card('LD-05', self.data, self.base))
        _, waits = gov.admission('P3.5-T02', self.data, self.base)
        self.assertFalse(any(text.startswith('LD-05 ') for text in waits))  # Product only.

    def test_new_scopes_are_evidence_obligations_not_approvals(self):
        for key in ('LD-01', 'LD-02', 'LD-03', 'LD-04', 'LD-08', 'LD-09', 'LD-23', 'LD-32', 'LD-33'):
            with self.subTest(rule=key):
                self.assertTrue(gov.delegated(self.data, key))
                self.assertNotIn(key, gov.effective_approvals(self.data, self.base))
                self.assertTrue(gov.evidence_tags(self.data, key))
                for task in gov.route(self.data, key)['tasks']:
                    self.assertIn(key, list(gov.risk_gaps(self.data, task, {})))
                    event = dict(self.event, task=task, rule=key, version='2026-12-19.1', state='VERIFIED')
                    self.assertIn(key, list(gov.risk_gaps(self.data, task, {(task, key): event})))
        for key in ('LD-05', 'LD-11', 'LD-15', 'LD-16'):
            self.assertFalse(gov.delegated(self.data, key))

    def test_missing_test_is_not_a_human_decision(self):
        _, waits = gov.admission('P1.4-T01', self.data, self.base)
        self.assertTrue(any('AI_EVIDENCE P1.4-T01 LD-16' in row for row in waits))
        self.assertNotIn('暂停的分支：LD-16', board.task_card('P1.4-T01', self.data))

    def test_card_history_cannot_release_new_lock_branch(self):
        card = self.data['tasks']['P2.1-T01']
        self.assertTrue(board.uses_card_review('P4.3-T01', self.data))
        _, waits = gov.admission('P2.1-T01', self.data, self.base)
        self.assertTrue(any('AI_EVIDENCE P2.1-T01 LD-03' in row for row in waits))
        card['stage_status'].update(card['admission']['component_review'])
        self.assertTrue(any(r['rule'] == 'GOV-13' and r['decision'] == 'LD-03'
                            for r in gov.consistency(self.data, sources=False)))
        card['stage_status'] = dict.fromkeys(('T3', 'T4'), 'PARTIAL_CARD_COMPONENT_ONLY')
        for status in ('ACCEPTED', 'REUSE_HOST_SAMPLE_PRODUCT_OPEN'):
            card['status'] = status
            self.assertTrue(any(r['rule'] == 'GOV-13' and r['decision'] == 'LD-03'
                                for r in gov.consistency(self.data, sources=False)))

    def test_open_legacy_observation_needs_trusted_authority(self):
        rows = [{'behavior_id': 'SIM-023.X', 'open_decision': 'LD-01'}]
        items = ['SIM-023.X: the ledger says DECISION_OPEN', 'missing evidence: LD-01 双端']
        for trusted, expected in [(None, 'HUMAN_DECISION'), (self.base, 'EVIDENCE_NEEDED')]:
            found = evidence.waiting_for(items, [], self.data, rows, trusted)
            self.assertEqual([r['category'] for r in found], [expected, expected])
        self.assertEqual(evidence.waiting_for(['missing evidence: LD-01 LD-11'], [], self.data,
                                              rows, self.base)[0]['category'], 'HUMAN_DECISION')

    def test_verification_report_requires_each_counterexample(self):
        event = dict(self.event, task='P1.1-T02', rule='LD-01', state='VERIFIED',
                     commit='a' * 40, evidence='docs/SIM_Architecture_Quick_Guide.md')
        self.data['ai_decisions'] = [event]
        report = ' '.join(event[k] for k in ('id', 'task', 'rule', 'version')) + '\n'
        tags = gov.evidence_tags(self.data, 'LD-01')
        with patch.object(gov, 'git') as git, patch.object(gov, 'is_ancestor', return_value=True):
            git.return_value.returncode = 0
            git.return_value.stdout = report + '\n'.join(tags)
            self.assertEqual(len(gov.risk_log(self.data, sources=True)[0]), len(tags))
            git.return_value.stdout = report + '\n'.join(tag + ' Suite.Case observed' for tag in tags)
            self.assertEqual(gov.risk_log(self.data, sources=True)[0], [])
        self.policy['routes']['LD-01']['checks'] = []
        self.assertFalse(gov.delegated(self.data, 'LD-01'))
        self.assertTrue(gov.risk_log(self.data)[0])

    def test_component_never_grants_product_or_transitive_acceptance(self):
        self.assertTrue(board.uses_card_review('P4.3-T01', self.data))
        self.assertFalse(board.uses_card_review('P7.3', self.data))
        self.assertFalse(board.satisfied('P2.1-T01', self.data['tasks']))
        self.data['tasks']['P2.1-T01']['stage_status']['T4'] = 'NOT_RUN'
        self.assertFalse(board.uses_card_review('P4.3-T01', self.data))

    def test_other_dependencies_still_block(self):
        self.data['tasks']['P2.2-T01']['status'] = 'PLANNED'
        self.data['tasks']['P2.3-T01'].update(status='PLANNED', depends_on=['P2.1-T01', 'P2.2-T01'])
        self.assertEqual(board.classify('P2.3-T01', self.data), ('blocked', ['P2.2-T01']))

    def test_evidence_is_bound_to_commit_task_event_and_rule(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            core = root / 'telephony_core_service'
            report = core / 'docs/evidence.md'
            report.parent.mkdir(parents=True)
            report.write_text('example-1 P2.4-T01 LD-34 ' + self.policy['version'])
            def git(*args):
                return subprocess.check_output(['git', '-C', directory, *args], text=True).strip()
            git('init', '-q')
            git('add', '.')
            git('-c', 'user.name=Test', '-c', 'user.email=test@example.invalid', 'commit', '-qm', 'evidence')
            with patch.object(gov, 'REPO', root), patch.object(gov, 'CORE', core):
                self.event.update(state='VERIFIED', evidence='docs/evidence.md', commit=git('rev-parse', 'HEAD'))
                self.data['ai_decisions'] = [self.event]
                errors, log = gov.risk_log(self.data, sources=True)
                self.assertEqual(errors, [])
                self.assertEqual(list(gov.risk_gaps(self.data, 'P2.4-T01', log)), [])
                self.event.update(id='wrong')
                self.assertTrue(gov.risk_log(self.data, sources=True)[0])
                self.event.update(id='example-1')
                report.write_text('changed')
                self.assertTrue(gov.risk_log(self.data, sources=True)[0])

    def test_append_only_structure(self):
        prefix = b'namespace N {\nTEST(S, Old) { EXPECT_TRUE(x); }\n'
        suffix = b'} // namespace N\n'
        good = b'TEST_F(S, New) { EXPECT_EQ("}", name); }\n'
        self.assertEqual(gov.added_cases(prefix+suffix, prefix+good+suffix), ['S.New'])
        for bad in (b'int changed;\n', b'#define X 1\n', b'TEST(S, B){ static int n; }\n',
                    b'TEST(S, DISABLED_B){ Run(); }\n', b'TEST(S, X){ Run();\n', b'namespace X {}\n'):
            self.assertEqual(gov.added_cases(prefix+suffix, prefix+bad+good+suffix), [])
        self.assertFalse(gov.added_cases(prefix+suffix, prefix.replace(b'TRUE', b'FALSE')+good+suffix))

    def test_t2_claim_pairs_exact_file_and_case(self):
        path = self.policy['legacy_paths'][0]
        name = 'telephony_core_service/' + path
        claim = dict(task='P2.4-T01', actor='test', source='test-assignment', stage='T2', path=path, case='S.New')
        with tempfile.TemporaryDirectory() as directory, patch.object(gov, 'REPO', Path(directory)):
            target = Path(directory) / name
            target.parent.mkdir(parents=True)
            target.write_bytes(b'namespace N {\nTEST(S, New) { Verify(); }\n}\n')
            with patch.object(gov.subprocess, 'run', return_value=subprocess.CompletedProcess(
                    [], 0, stdout=b'namespace N {\n}\n')):
                def check():
                    return gov.legacy_append_check('HEAD', self.base, self.data, [name])[0]
                self.assertEqual(check()['severity'], 'review')
                self.data['legacy_test_claims'] = [claim]
                self.assertIn('已追加', check()['message'])
                for change in (dict(case='S.Other'), dict(source=''), dict(stage='T3'), dict(task='P7.3'),
                               dict(path='not-registered')):
                    self.data['legacy_test_claims'] = [dict(claim, **change)]
                    self.assertEqual(check()['rule'], 'GOV-14')


if __name__ == '__main__':
    unittest.main()
