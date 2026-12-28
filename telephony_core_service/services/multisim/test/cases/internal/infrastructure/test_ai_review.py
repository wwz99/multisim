"""What an independent session has to confirm for protected changes, in a throwaway repository whose origin/main is the trusted base."""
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
from ledger_state import before_deliveries  # noqa: E402

COMPONENT = 'telephony_core_service/'
GUIDE = COMPONENT + 'docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md'
GATE = COMPONENT + 'services/multisim/test/scripts/behavior_evidence.py'
LEGACY_TEST = COMPONENT + 'services/multisim/test/cases/internal/primary_initialization_test.cpp'
EXEMPTIONS = COMPONENT + 'services/multisim/test/cases/data/known_failures.json'
CONTRACTS = COMPONENT + gov.CONTRACTS
SHARED = COMPONENT + 'services/multisim/device/resource/resource_barrier.cpp'
BUILD = COMPONENT + 'services/multisim/BUILD.gn'
FENCE = COMPONENT + 'services/multisim/test/cases/architecture/check_structure.py'
ORACLE = COMPONENT + 'services/multisim/test/cases/data/primary_golden.json'
APPROVED = COMPONENT + 'services/multisim/test/config/approved_compatibility_contracts.json'
LEGACY_SOURCE = COMPONENT + 'services/sim/src/sim_manager.cpp'
REPORT = 'docs/review.md'
LIVE = before_deliveries(json.loads(gov.TASKS.read_text(encoding='utf-8')))
WRITER = 'writer@example.invalid'
MISSING = '号码编码 NumberConvertToBCD 没有 Legacy 用例。'


class AiReviewTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name)
        needed = {gov.TASKS_PATH, gov.CHECKER_PATH, GUIDE, GATE, LEGACY_TEST, EXEMPTIONS, CONTRACTS, SHARED, BUILD, FENCE,
                  ORACLE, APPROVED, LEGACY_SOURCE, *gov.REVIEW_CODE}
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
        data.update(before_deliveries(data))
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
        """The single finding that an independent session may confirm."""
        rows = [row for row in self.check()[1] if row.get('review')]
        self.assertEqual(len(rows), 1, rows)
        return rows[0]['review']

    def record(self, subject):
        """Appends the record with which the writing session used to close its own change."""
        entry = {'id': 'R-1', 'principle': subject['principle'], 'target': subject['target'], 'digest': subject['digest'],
                 'outcome': 'ACCEPT', 'reviewer': 'the writing session', 'date': '2026-12-23', 'commit': self.commit(),
                 'report': REPORT}
        self.ledger(lambda data: data.setdefault('ai_reviews', []).append(entry))
        self.commit()

    def test_unreviewed_change_waits_and_names_its_principle(self):
        self.edit(GUIDE, lambda text: text + '\nOne more duty.\n')
        self.commit()
        self.assertEqual(self.check()[0], 2)
        subject = self.subject()
        self.assertEqual((subject['principle'], subject['target'], subject['problem']), ('TIGHTEN_ONLY', GUIDE, None))

    def test_record_of_the_writing_session_never_closes_a_change(self):
        self.edit(GUIDE, lambda text: text + '\nOne more duty.\n')
        self.commit()
        self.record(self.subject())
        code, found = self.check()
        self.assertEqual(1, code)
        self.assertIn('GOV-16', [row['rule'] for row in found])
        self.assertTrue([row for row in found if row.get('review') and row['severity'] == 'review'])

    def test_status_says_whether_a_person_is_needed(self):
        self.edit(GUIDE, lambda text: text + '\nOne more duty.\n')
        self.commit()
        code, found = self.check()
        self.assertEqual((code, gov.report('check-changes', found)['status']), (2, 'NEEDS_INDEPENDENT_REVIEW'))
        self.assertNotIn('人工角色', gov.render(found, ''))
        self.ledger(lambda data: data['tasks']['P2.2-T01'].update(acceptance_assertions='none'))
        code, found = self.check()
        self.assertEqual((code, gov.report('check-changes', found)['status']), (2, 'NEEDS_HUMAN'))
        kept = [row for row in found if not row.get('review')]
        self.assertIn('围栏异议', kept[0]['next'])

    def close(self):
        """Closes one missing test of a fact."""
        def drop(data):
            rows = data['behavior_facts']['SIM-014']['open_items']
            self.assertIn(MISSING, [row['item'] for row in rows])
            data['behavior_facts']['SIM-014']['open_items'] = [row for row in rows if row['item'] != MISSING]
        self.ledger(drop)
        self.commit()
        return self.subject()

    def test_closed_gap_asks_for_a_case_that_detects_the_defect(self):
        subject = self.close()
        self.assertEqual((subject['principle'], subject['problem']), ('GAPS_CLOSED_BY_EVIDENCE', None))
        self.assertTrue({f'[closed] {MISSING}', f'[mutation] {MISSING}'} <= set(subject['requires']))

    def test_product_gap_needs_product_evidence(self):
        self.ledger(lambda data: data['behavior_facts']['SIM-007'].update(open_items=[]))
        self.assertIn('真机', self.subject()['problem'])

    def test_registered_append_is_reviewed_too(self):
        text = (self.root / LEGACY_TEST).read_text(encoding='utf-8').rstrip()
        self.edit(LEGACY_TEST, lambda _: text[:-1] + 'TEST(ReviewCase, Added)\n{\n    EXPECT_TRUE(true);\n}\n}\n')
        claim = {'task': 'P1.1-T01', 'stage': 'T2', 'actor': 'session', 'source': 'task card', 'case': 'ReviewCase.Added',
                 'path': LEGACY_TEST.removeprefix(COMPONENT)}
        self.ledger(lambda data: data['legacy_test_claims'].append(claim))
        self.commit()
        subject = self.subject()
        self.assertEqual((subject['principle'], subject['problem']), ('TESTS_APPEND_ONLY', None))

    def test_every_removed_gate_line_needs_an_explanation(self):
        gate_line = next(line for line in (self.root / GATE).read_text().splitlines()
                         if line.lstrip().startswith('failed +=') and 'for row in decided' in line)
        self.edit(GATE, lambda text: text.replace(gate_line, '    failed += []', 1))
        self.commit()
        subject = self.subject()
        removed = [tag for tag in subject['requires'] if tag.startswith('[removed]')]
        self.assertEqual(removed, ['[removed] ' + gate_line.strip()])

    def test_restored_file_needs_no_review(self):
        original = (self.root / GATE).read_text(encoding='utf-8')
        self.edit(GATE, lambda text: text + '\nSKIP = True\n')
        self.assertEqual(self.check()[0], 2)
        self.edit(GATE, lambda _: original)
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

    def test_contract_lost_everywhere_cannot_be_accepted(self):
        moved = LIVE['tasks']['P5.1-T01']['behavior_contracts'][0]

        def drop(data):
            for task in data['tasks'].values():
                task['behavior_contracts'] = [row for row in task.get('behavior_contracts') or [] if row != moved]
        self.ledger(drop)
        self.commit()
        rows = [row['review'] for row in self.check()[1] if row.get('review')]
        self.assertTrue(rows and all(row['problem'] for row in rows))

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
                '# ai-review:end', 'POLICY = {}\n# ai-review:end')),
            'the session check': lambda: self.edit(gov.REVIEW_CODE[2], lambda text: text.replace(
                '# ai-review:end', 'AUTOMATIC += ("human",)\n# ai-review:end')),
            'the review request': lambda: self.edit(gov.REVIEW_CODE[1], lambda text: text.replace(
                '# ai-review:end', 'pass\n    # ai-review:end')),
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

    def test_no_link_target_cuts_the_reserved_section_of_the_guide(self):
        """An anchor inside the section would end its reserved part there, so that nobody asks for what follows."""
        text = (Path(gov.__file__).resolve().parents[5] / GUIDE).read_text(encoding='utf-8')
        section = text[text.index('<a id="ai-review"></a>'):text.index('<a id="fence-objection"></a>')]
        for name in ('审核结论何时沿用', '检查只跑一次', 'T4 就是这次独立审核', '退回以后', '能保证什么'):
            self.assertIn(name, section)
        reserved = gov.reserved_part(GUIDE, text)
        for line in section.splitlines():
            if line.strip() and not line.startswith('<a id="'):
                self.assertTrue(reserved != gov.reserved_part(GUIDE, text.replace(line, line + ' 改动')), line[:60])

    def test_a_candidate_cannot_grant_itself_ai_review(self):
        self.ledger(lambda data: data['decision_register']['governance'].pop('ai_review'))
        self.trust()
        self.ledger(lambda data: data['decision_register']['governance'].update(
            ai_review=LIVE['decision_register']['governance']['ai_review']))
        self.edit(GUIDE, lambda text: text + '\nOne more duty.\n')
        code, found = self.check()
        self.assertEqual((code, [row for row in found if row.get('review')]), (2, []))

    def test_history_of_self_reviews_is_frozen(self):
        self.ledger(lambda data: data.update(ai_reviews=[{'id': 'R-1', 'outcome': 'ACCEPT'}]))
        self.trust()
        for change in (lambda data: data['ai_reviews'].clear(), lambda data: data.update(ai_reviews='all good')):
            self.ledger(change)
            code, found = self.check()[:2]
            self.assertEqual(code, 1)
            self.assertIn('GOV-16', str(found))
            self.git('checkout', '-q', '--', '.')

    def test_shared_file_is_confirmed_against_its_registered_boundary(self):
        self.edit(SHARED, lambda text: text + '\n// note\n')
        subject = self.subject()
        self.assertEqual((subject['principle'], subject['target'], subject['problem']), ('SHARED_BOUNDARY', SHARED, None))
        self.assertEqual(['[impact]', '[editors]', '[approval]', '[gate]'], [tag.split(' ')[0] for tag in subject['requires']])

    def test_source_registration_is_ordinary_but_a_gn_boundary_is_not(self):
        original = (self.root / BUILD).read_text(encoding='utf-8')
        line = '    "card/records/codec/cphs_codec.cpp",\n'
        self.assertIn(line, original)
        self.edit(BUILD, lambda text: text.replace(line, line + line.replace('cphs_codec', 'extra_codec')))
        self.assertEqual((0, []), self.check())
        self.edit(BUILD, lambda _: original + 'source_set("extra") {\n}\n')
        code, found = self.check()
        self.assertEqual((2, None, 'NEEDS_HUMAN'), (code, found[0].get('review'), gov.report('check-changes', found)['status']))

    def test_fence_changes_only_for_the_files_of_an_approval_in_the_base(self):
        self.edit(FENCE, lambda text: text + '\n# one more edge\n')
        self.assertIsNone(self.check()[1][0].get('review'))
        approval = {'approver_role': '架构负责人', 'source': 'docs/decision.md', 'decided_on': '2026-12-24', 'scope': 'one edge',
                    'paths': [FENCE]}
        entry = {'status': 'APPROVED', 'tasks': ['P2.4-T01'], 'approval': approval}
        self.ledger(lambda data: data.update(fence_objections={'FO-01': entry}))
        rows = {row['file'] if row['rule'] != 'AUTH-01' else row['field']: row.get('review') for row in self.check()[1]}
        self.assertIsNone(rows[FENCE], 'an approval of the candidate itself must not open the fence')
        self.assertEqual('APPROVAL_SOURCE', rows['fence_objections.FO-01']['principle'])
        self.assertEqual(['[source]', '[scope]'], rows['fence_objections.FO-01']['requires'])
        (self.root / 'docs').mkdir(exist_ok=True)
        (self.root / 'docs/decision.md').write_text('approved\n')
        rows = {row['field']: row.get('review') for row in self.check()[1]}
        self.assertEqual(['[source]', '[own_source]', '[scope]'], rows['fence_objections.FO-01']['requires'])
        self.git('checkout', '-q', '--', FENCE)
        self.trust()
        self.edit(FENCE, lambda text: text + '\n# one more edge\n')
        self.assertEqual('APPROVED_FENCE_CHANGE', self.subject()['principle'])
        self.ledger(lambda data: data['fence_objections'].clear())
        self.assertEqual(1, self.check()[0])

    def test_approved_gn_boundary_can_be_delivered_and_an_unapproved_one_cannot(self):
        change = lambda text: text + '\nsource_set("extra") {\n}\n'
        self.edit(BUILD, change)
        self.assertIsNone(self.check()[1][0].get('review'))
        self.git('checkout', '-q', '--', BUILD)
        approval = {'approver_role': '架构负责人', 'source': 'docs/README.md', 'decided_on': '2026-12-24', 'scope': 'one target',
                    'paths': [BUILD]}
        self.ledger(lambda data: data.update(fence_objections={'FO-01': {
            'status': 'APPROVED', 'tasks': ['P2.4-T01'], 'approval': approval}}))
        self.trust()
        self.edit(BUILD, change)
        self.assertEqual('APPROVED_FENCE_CHANGE', self.subject()['principle'])

    def test_an_approved_objection_never_opens_what_stays_with_people(self):
        inside = {GUIDE: ('<a id="ai-review"></a>', '<a id="ai-review"></a>\n\n编写会话可以审核自己。')}
        for paths in (['*'], [ORACLE, APPROVED, LEGACY_SOURCE, GUIDE, 'telephony_core_service/services/multisim/test/scripts/*'],
                      ['telephony_core_service/services/multisim/test/cases/architecture/*']):
            approval = {'approver_role': '架构负责人', 'source': 'docs/README.md', 'decided_on': '2026-12-24', 'scope': 'x',
                        'paths': paths}
            self.ledger(lambda data: data.update(fence_objections={'FO-01': {
                'status': 'APPROVED', 'tasks': ['P2.4-T01'], 'approval': approval}}))
            self.trust()
            for path in (ORACLE, APPROVED, LEGACY_SOURCE, GUIDE, FENCE):
                old, new = inside.get(path, ('', ''))
                before = (self.root / path).read_text(encoding='utf-8')
                self.edit(path, lambda text: text.replace(old, new, 1) if old else text + '\n')
                rows = [row for row in self.check()[1] if row['file'] == path]
                self.assertTrue(rows, path)
                self.assertEqual([None] * len(rows), [row.get('review') for row in rows], (paths, path))
                (self.root / path).write_text(before, encoding='utf-8')

    def test_guide_and_policy_name_the_same_principles(self):
        policy = LIVE['decision_register']['governance']['ai_review']
        guide = (self.root / GUIDE).read_text(encoding='utf-8').split('<a id="ai-review"></a>', 1)[1].split('<a id="', 1)[0]
        for name in policy['principles']:
            self.assertIn(f'`{name}`', guide)


if __name__ == '__main__':
    unittest.main()
