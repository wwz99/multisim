"""Evidence-based AI self review of protected changes, run in a throwaway repository whose origin/main is the trusted base."""
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'scripts'))
import decision_governance as gov

COMPONENT = 'telephony_core_service/'
GUIDE = COMPONENT + 'docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md'
GATE = COMPONENT + 'services/multisim/test/scripts/behavior_evidence.py'
LEGACY_TEST = COMPONENT + 'services/multisim/test/cases/internal/primary_initialization_test.cpp'
EXEMPTIONS = COMPONENT + 'services/multisim/test/cases/data/known_failures.json'
CONTRACTS = COMPONENT + gov.CONTRACTS
REPORT = 'docs/review.md'
LIVE = json.loads(gov.TASKS.read_text(encoding='utf-8'))
WRITER = 'writer@example.invalid'
MISSING = '号码编码 NumberConvertToBCD 没有 Legacy 用例。'


class AiReviewTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name)
        needed = {gov.TASKS_PATH, gov.CHECKER_PATH, GUIDE, GATE, LEGACY_TEST, EXEMPTIONS, CONTRACTS}
        needed.update(path for path in gov.approval_records(LIVE) if path.startswith(COMPONENT))
        for path in needed:
            target = self.root / path
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(gov.REPO / path, target)
        self.ledger(self.prepare_fixture)
        self.git('init', '-q', '-b', 'main')
        self.trust()
        core = self.root / 'telephony_core_service'
        for name, value in (('REPO', self.root), ('CORE', core), ('TASKS', self.root / gov.TASKS_PATH),
                            ('PRODUCTION', core / 'services/multisim')):
            patcher = patch.object(gov, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    @staticmethod
    def prepare_fixture(data):
        # The throwaway history contains no commits from the live risk log.
        data['ai_decisions'] = []
        data['ai_reviews'] = []
        # Exercise review before the gap was closed and the shared contract moved.
        gaps = data['behavior_facts']['SIM-014']['open_items']
        if not any(row['item'] == MISSING for row in gaps):
            gaps.append({'kind': 'test', 'aspect': 'tests', 'item': MISSING, 'blocks': 'T3',
                         'tasks': ['P2.4-T01'], 'follow_up': 'P2.4-T01'})
        shared = data['tasks']['P5.1-T01']['behavior_contracts'][0]
        contracts = data['tasks']['P2.2-T01']['behavior_contracts']
        if shared not in contracts:
            contracts.append(shared)

    def git(self, *args, email=WRITER):
        return subprocess.run(['git', '-C', str(self.root), '-c', 'user.name=t', '-c', f'user.email={email}', *args],
                              capture_output=True, text=True, check=True).stdout.strip()

    def commit(self, email=WRITER):
        self.git('add', '-A')
        self.git('commit', '-q', '--allow-empty', '-m', 'change', email=email)
        return self.git('rev-parse', 'HEAD')

    def trust(self):
        self.git('update-ref', 'refs/remotes/origin/main', self.commit())

    def edit(self, path, change):
        target = self.root / path
        target.write_text(change(target.read_text(encoding='utf-8')), encoding='utf-8')

    def ledger(self, change):
        def apply(text):
            data = json.loads(text)
            change(data)
            return json.dumps(data, ensure_ascii=False, indent=2) + '\n'
        self.edit(gov.TASKS_PATH, apply)

    def check(self):
        code, _, found, _ = gov.check_changes()
        return code, found

    def subject(self):
        """The single finding that an AI session may review."""
        rows = [row for row in self.check()[1] if row.get('review')]
        self.assertEqual(len(rows), 1, rows)
        return rows[0]['review']

    def review(self, subject, outcome='ACCEPT', skip=(), name='R-1', note='python3 check.py returned the same findings'):
        """Commits a complete report as the writer of the change and appends its record."""
        lines = [f'Review: {name}', f"Target: {subject['target']}", f"Principle: {subject['principle']}",
                 f"Digest: {subject['digest']}", f'Result: {outcome}', '[reason] it drops a check']
        lines += [f'{tag} => {note}' for tag in subject['requires']
                  if tag not in skip]
        (self.root / COMPONENT / REPORT).write_text('\n'.join(lines) + '\n', encoding='utf-8')
        commit = self.commit()
        record = {'id': name, 'principle': subject['principle'], 'target': subject['target'],
                  'digest': subject['digest'], 'outcome': outcome, 'reviewer': 'the writing session',
                  'date': '2026-12-23', 'commit': commit, 'report': REPORT}
        self.ledger(lambda data: data.setdefault('ai_reviews', []).append(record))
        self.commit()

    def assertRefused(self, text=''):
        code, found = self.check()
        self.assertEqual(code, 1, found)
        messages = [row['message'] for row in found if row['rule'] == 'GOV-16']
        self.assertTrue(any(text in message for message in messages), messages)

    def test_unreviewed_change_waits_and_names_its_principle(self):
        self.edit(GUIDE, lambda text: text + '\nOne more duty.\n')
        self.commit()
        self.assertEqual(self.check()[0], 2)
        subject = self.subject()
        self.assertEqual((subject['principle'], subject['target'], subject['problem']), ('TIGHTEN_ONLY', GUIDE, None))

    def test_self_review_replaces_the_signature_and_stays_visible(self):
        self.edit(GUIDE, lambda text: text + '\nOne more duty.\n')
        self.commit()
        self.review(self.subject())
        code, found = self.check()
        self.assertEqual((code, [row['severity'] for row in found]), (0, ['reviewed']))
        self.assertEqual(gov.report('check-changes', found)['status'], 'PASS')

    def test_change_and_review_in_one_commit_is_no_review(self):
        self.edit(GUIDE, lambda text: text + '\nOne more duty.\n')
        self.review(self.subject())
        self.assertRefused('先提交')

    def test_status_says_whether_a_person_is_needed(self):
        self.edit(GUIDE, lambda text: text + '\nOne more duty.\n')
        self.commit()
        code, found = self.check()
        self.assertEqual((code, gov.report('check-changes', found)['status']), (2, 'NEEDS_SELF_REVIEW'))
        self.assertNotIn('人工角色', gov.render(found, ''))
        self.ledger(lambda data: data['tasks']['P2.2-T01'].update(acceptance_assertions='none'))
        code, found = self.check()
        self.assertEqual((code, gov.report('check-changes', found)['status']), (2, 'NEEDS_HUMAN'))
        kept = [row for row in found if not row.get('review')]
        self.assertIn('不等待', kept[0]['next'])

    def close(self):
        """Closes one missing test of a fact."""
        def drop(data):
            rows = data['behavior_facts']['SIM-014']['open_items']
            self.assertIn(MISSING, [row['item'] for row in rows])
            data['behavior_facts']['SIM-014']['open_items'] = [row for row in rows if row['item'] != MISSING]
        self.ledger(drop)
        self.commit()
        return self.subject()

    def test_gap_closes_with_an_existing_case(self):
        subject = self.close()
        self.assertEqual((subject['principle'], subject['problem']), ('GAPS_CLOSED_BY_EVIDENCE', None))
        self.assertTrue({f'[closed] {MISSING}', f'[mutation] {MISSING}'} <= set(subject['requires']))
        self.review(subject, note='RealSimPrimary.ShowNumberReadsAccountAfterMsisdnFailure passed')
        self.assertEqual(self.check()[0], 0)

    def test_gap_stays_open_without_a_real_case(self):
        self.review(self.close(), note='Invented.CaseThatNobodyWrote passed')
        self.assertRefused('用例')

    def test_product_gap_needs_product_evidence(self):
        self.ledger(lambda data: data['behavior_facts']['SIM-007'].update(open_items=[]))
        self.assertIn('真机', self.subject()['problem'])

    def test_registered_append_is_self_reviewed_too(self):
        text = (self.root / LEGACY_TEST).read_text(encoding='utf-8').rstrip()
        self.edit(LEGACY_TEST, lambda _: text[:-1] + 'TEST(ReviewCase, Added)\n{\n    EXPECT_TRUE(true);\n}\n}\n')
        claim = {'task': 'P1.1-T01', 'stage': 'T2', 'actor': 'session', 'source': 'task card', 'case': 'ReviewCase.Added',
                 'path': LEGACY_TEST.removeprefix(COMPONENT)}
        self.ledger(lambda data: data['legacy_test_claims'].append(claim))
        self.commit()
        subject = self.subject()
        self.assertEqual((subject['principle'], subject['problem']), ('TESTS_APPEND_ONLY', None))

    def test_uncommitted_change_cannot_be_reviewed(self):
        self.edit(GUIDE, lambda text: text + '\nOne more duty.\n')
        subject = self.subject()
        self.git('stash', '-q')
        self.review(subject)
        self.git('stash', 'pop', '-q')
        self.assertRefused('提交')

    def test_change_after_the_review_is_not_covered(self):
        self.edit(GUIDE, lambda text: text + '\nOne more duty.\n')
        self.commit()
        self.review(self.subject())
        self.edit(GUIDE, lambda text: text + '\nExcept on Fridays.\n')
        self.commit()
        self.assertRefused('摘要')

    def test_every_removed_gate_line_needs_an_explanation(self):
        gate_line = next(line for line in (self.root / GATE).read_text().splitlines()
                         if line.lstrip().startswith('failed +=') and 'for row in decided' in line)
        self.edit(GATE, lambda text: text.replace(gate_line, '    failed += []', 1))
        self.commit()
        subject = self.subject()
        removed = [tag for tag in subject['requires'] if tag.startswith('[removed]')]
        self.assertEqual(len(removed), 1)
        self.review(subject, skip=removed)
        self.assertRefused('[removed]')

    def test_returned_change_is_restored_without_a_person(self):
        original = (self.root / GATE).read_text(encoding='utf-8')
        self.edit(GATE, lambda text: text + '\nSKIP = True\n')
        self.commit()
        self.review(self.subject(), outcome='RETURN')
        code, found = self.check()
        self.assertEqual((code, found[0]['ai_may_fix'], found[0]['category']), (1, True, 'AI_FIXABLE'))
        self.edit(GATE, lambda _: original)
        self.commit()
        self.assertEqual(self.check(), (0, []))

    def test_contract_may_move_only_to_a_task_that_already_has_it(self):
        fixture = json.loads((self.root / gov.TASKS_PATH).read_text(encoding='utf-8'))
        moved = fixture['tasks']['P5.1-T01']['behavior_contracts'][0]
        self.assertIn(moved, fixture['tasks']['P2.2-T01']['behavior_contracts'])
        self.ledger(lambda data: data['tasks']['P2.2-T01'].update(behavior_contracts=['Handled by P5.1.']))
        self.commit()
        subject = self.subject()
        self.assertEqual(subject['principle'], 'REQUIREMENT_KEPT')
        self.assertIn('没有原文保留', subject['problem'])

    def test_contract_kept_verbatim_elsewhere_is_reviewable(self):
        moved = LIVE['tasks']['P5.1-T01']['behavior_contracts'][0]

        def move(data):
            rows = data['tasks']['P2.2-T01']['behavior_contracts']
            rows[rows.index(moved)] = 'Opening a channel is handled by P5.1.'
        self.ledger(move)
        self.commit()
        subject = self.subject()
        self.assertIsNone(subject['problem'])
        self.review(subject)
        self.assertEqual(self.check()[0], 0)

    def test_contract_lost_everywhere_is_refused_even_when_accepted(self):
        moved = LIVE['tasks']['P5.1-T01']['behavior_contracts'][0]

        def drop(data):
            for task in data['tasks'].values():
                task['behavior_contracts'] = [row for row in task.get('behavior_contracts') or [] if row != moved]
        self.ledger(drop)
        self.commit()
        rows = [row['review'] for row in self.check()[1] if row.get('review')]
        self.assertTrue(rows and all(row['problem'] for row in rows))
        self.review(rows[0])
        self.assertRefused()

    def test_ownership_may_grow_but_not_shrink_or_weaken(self):
        def grow(data):
            data['shared_file_ownership'][0]['paths'].append('services/multisim/new_shared/')
        self.ledger(grow)
        self.commit()
        subject = self.subject()
        self.assertEqual((subject['principle'], subject['problem']), ('PROTECTION_GROWS', None))
        for weaken in (lambda row: row['paths'].pop(0), lambda row: row.update(reviewer_role='nobody'),
                       lambda row: row.update(approval='none'), lambda row: row.update(editors='anyone')):
            self.git('checkout', '-q', '--', '.')
            self.ledger(lambda data: weaken(data['shared_file_ownership'][0]))
            self.assertTrue(self.subject()['problem'])

    def append_case(self, text, body='EXPECT_TRUE(true);'):
        head, _ = text.rstrip().rsplit('}', 1)
        return self.with_include(head) + ('struct Extra { int value; };\nTEST(ReviewCase, Added)\n{\n    '
                                          + body + '\n}\n}\n')

    @staticmethod
    def with_include(text):
        return text.replace('#include', '#include <list>\n#include', 1)

    def test_legacy_tests_may_only_be_appended(self):
        original = (self.root / LEGACY_TEST).read_text(encoding='utf-8')
        self.edit(LEGACY_TEST, self.append_case)
        self.commit()
        subject = self.subject()
        self.assertEqual((subject['principle'], subject['problem']), ('TESTS_APPEND_ONLY', None))
        self.assertTrue({'[alone] ReviewCase.Added', '[together] ReviewCase.Added'} <= set(subject['requires']))
        for bad in (self.append_case(original).replace('EXPECT_EQ', 'EXPECT_NE', 1),
                    self.append_case(original).replace('{\n', '{\n    return;\n', 1),
                    self.append_case(original, 'GTEST_SKIP();'),
                    self.append_case(original).replace('#include <list>', '#define EXPECT_EQ(a, b)'),
                    self.with_include(original)):
            self.edit(LEGACY_TEST, lambda _: bad)
            self.assertTrue(self.subject()['problem'])

    def test_reserved_changes_stay_with_people(self):
        section = '<a id="ai-review"></a>'
        changes = {
            'the principles': lambda: self.edit(GUIDE, lambda text: text.replace(section, section + '\nAnything goes.\n')),
            'the review code': lambda: self.edit(gov.CHECKER_PATH, lambda text: text.replace(
                '# ai-review:end', 'REVIEW_FIELDS = ()\n# ai-review:end')),
            'the review policy': lambda: self.ledger(lambda data: data['decision_register']['governance'][
                'ai_review'].update(kinds=[])),
            'an approved difference': lambda: self.edit(CONTRACTS, lambda text: text + '\n'),
            'a failure exemption': lambda: self.edit(EXEMPTIONS, lambda text: text + '\n'),
            'an acceptance rule': lambda: self.ledger(lambda data: data['tasks']['P2.2-T01'].update(
                acceptance_assertions='none')),
            'a wider scope': lambda: self.ledger(lambda data: data['tasks']['P2.2-T01']['permitted_scope'].append('x/')),
        }
        for name, change in changes.items():
            with self.subTest(name):
                change()
                code, found = self.check()
                self.assertEqual((code, [row for row in found if row.get('review')]), (2, []))
                self.git('checkout', '-q', '--', '.')

    def test_a_candidate_cannot_grant_itself_ai_review(self):
        self.ledger(lambda data: data['decision_register']['governance'].pop('ai_review'))
        self.trust()
        self.ledger(lambda data: data['decision_register']['governance'].update(
            ai_review=LIVE['decision_register']['governance']['ai_review']))
        self.edit(GUIDE, lambda text: text + '\nOne more duty.\n')
        code, found = self.check()
        self.assertEqual((code, [row for row in found if row.get('review')]), (2, []))

    def test_malformed_or_rewritten_records_fail(self):
        self.edit(GUIDE, lambda text: text + '\nOne more duty.\n')
        self.commit()
        self.review(self.subject())
        self.ledger(lambda data: data['ai_reviews'][0].update(report='../' + REPORT))
        self.assertRefused()
        self.ledger(lambda data: data.update(ai_reviews='all good'))
        self.assertEqual(self.check()[0], 1)
        self.git('checkout', '-q', '--', '.')
        self.trust()
        self.ledger(lambda data: data['ai_reviews'].clear())
        self.assertEqual(self.check()[0], 1)

    def test_guide_and_policy_name_the_same_principles(self):
        policy = LIVE['decision_register']['governance']['ai_review']
        guide = (self.root / GUIDE).read_text(encoding='utf-8').split('<a id="ai-review"></a>', 1)[1].split('<a id="', 1)[0]
        for name in policy['principles']:
            self.assertIn(f'`{name}`', guide)


if __name__ == '__main__':
    unittest.main()
