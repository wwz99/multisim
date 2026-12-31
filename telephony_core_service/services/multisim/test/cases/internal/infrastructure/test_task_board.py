#!/usr/bin/env python3
"""Admission derivation and consistency rules of the migration task ledger."""
import contextlib
import copy
import io
import json
import re
import sys
import tempfile
import unittest
from pathlib import Path

TEST = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(TEST / 'scripts'))
import audit_replacement_execution as execution_audit  # noqa: E402
import task_board  # noqa: E402
from ledger_state import before_deliveries  # noqa: E402


def fact(status='SOURCE_CONFIRMED_PARTIAL', open_items=(), decisions=(), tasks=('A', 'B')):
    """Builds one behavior fact."""
    return {'label': 'label', 'status': status, 'confirmed_behavior': None if status == 'INFERRED' else 'text',
            'legacy_current_definitions': [{'path': 'x.cpp', 'line': 1, 'symbol': 'X::Y'}],
            'target_inventory_status': 'HOST_SLICE', 'task_ids': list(tasks), 'existing_tests': [{'case': 'S.Cphs'}],
            'open_items': list(open_items), 'decisions': list(decisions)}


def item(kind='test', blocks='T3', tasks=('A',)):
    """Builds one open item of a fact."""
    return {'kind': kind, 'aspect': 'result', 'item': 'missing ' + kind, 'blocks': blocks,
            'tasks': list(tasks), 'follow_up': 'A'}


def task(status='T1_T2_READY', depends_on=(), successors=(), **extra):
    """Builds one task."""
    return {'title': 'title', 'owner': 'Card', 'package': 'P1', 'status': status, 'sim_ids': ['SIM-1'],
            'depends_on': list(depends_on), 'successors': list(successors), 'parallel_candidates': [],
            'permitted_scope': ['card/a/'], 'target_existing_files': [], 'legacy_source': [{'path': 'x.cpp'}],
            'product_gate': 'gate', **extra}


def ledger(tasks, facts=None, decisions=None):
    """Builds a minimal valid ledger."""
    facts = facts or {'SIM-1': fact()}
    rows = [{'paths': ['card/shared/'], 'maintainer_role': 'Card 运行时维护人', 'reviewer_role': '架构负责人',
             'approval': 'a', 'business_owner': 'Card', 'editors': 'A', 'test_gate_maintainer_role': 'T', 'gate': 'g',
             'conflict': 'c', 'assignment_state': 'ROLE_ONLY', 'assignee': None}]
    live = json.loads(task_board.TASKS.read_text(encoding='utf-8'))
    return {'date': '2026-12-15', 'tasks': tasks, 'behavior_facts': facts, 'shared_file_ownership': rows,
            'shared_file_governance': {'assignment_status': 'NOT_REQUIRED'},
            'development_guide': live['development_guide'], 'milestones': live['milestones'],
            'legacy_evidence_review': live['legacy_evidence_review'],
            'decision_register': {'handling_definitions': live['decision_register']['handling_definitions'],
                                  'items': decisions or {},
                                  # The formal index must accompany the approved-difference list of the live tree.
                                  'formal_decisions': live['decision_register']['formal_decisions'],
                                  'historical_proposals': live['decision_register']['historical_proposals'],
                                  'governance': live['decision_register']['governance']}}


def decision(handling='DECISION_REQUIRED', tasks=('A',)):
    """Builds one register item."""
    return {'title': 'd', 'handling': handling, 'tasks': list(tasks), 'facts': ['SIM-1'], 'legacy_anchors': [],
            'finding': 'f', 'question': 'q', 'recommendation': 'r', 'decider_role': '架构负责人', 'blocks': 'branch X',
            'resolution': None}


def pair(status_a='T1_T2_READY'):
    """Two tasks where B depends on A."""
    return {'A': task(status_a, successors=['B']), 'B': task('PLANNED', depends_on=['A'])}


class Admission(unittest.TestCase):
    """T1 to T4 states derived from dependencies, facts and decisions."""

    def state(self, data, name, stage):
        return task_board.admission(name, data)[stage][0]

    def test_open_test_item_keeps_t3_behind_own_t2(self):
        data = ledger(pair(), {'SIM-1': fact(open_items=[item()])})
        self.assertEqual(self.state(data, 'A', 'T1'), 'OPEN')
        self.assertEqual(self.state(data, 'A', 'T2'), 'OPEN')
        self.assertEqual(self.state(data, 'A', 'T3'), 'AFTER_T2')

    def test_item_of_another_task_does_not_block(self):
        data = ledger(pair(), {'SIM-1': fact(open_items=[item(tasks=('B',))])})
        self.assertEqual(self.state(data, 'A', 'T3'), 'OPEN')

    def test_product_evidence_does_not_block_t3(self):
        data = ledger(pair(), {'SIM-1': fact(open_items=[item('external', 'T4')])})
        self.assertEqual(self.state(data, 'A', 'T3'), 'OPEN')

    def test_required_external_input_blocks_t3(self):
        data = ledger(pair(), {'SIM-1': fact(open_items=[item('external', 'T3')])})
        self.assertEqual(self.state(data, 'A', 'T3'), 'BLOCKED')

    def test_unmet_predecessor_leaves_legacy_characterization_only(self):
        data = ledger(pair())
        self.assertEqual(self.state(data, 'B', 'T1'), 'OPEN')
        self.assertEqual(self.state(data, 'B', 'T2'), 'LEGACY_ONLY')
        self.assertEqual(self.state(data, 'B', 'T3'), 'BLOCKED')
        self.assertIn('A', ' '.join(task_board.admission('B', data)['T3'][1]))

    def test_host_done_predecessor_opens_successor(self):
        data = ledger(pair(task_board.HOST_DONE))
        self.assertEqual(self.state(data, 'A', 'T3'), 'HOST_DONE')
        self.assertEqual(self.state(data, 'B', 'T3'), 'OPEN')

    def test_partly_implemented_predecessor_keeps_successor_blocked(self):
        tasks = pair(task_board.HOST_DONE)
        tasks['A']['admission'] = {'host_remaining': 'rest'}
        data = ledger(tasks)
        self.assertEqual(self.state(data, 'A', 'T3'), 'HOST_PARTIAL')
        self.assertEqual(self.state(data, 'B', 'T3'), 'BLOCKED')

    def test_inferred_fact_blocks_t2_and_t3(self):
        data = ledger(pair(), {'SIM-1': fact('INFERRED')})
        self.assertEqual(self.state(data, 'A', 'T1'), 'OPEN')
        self.assertEqual(self.state(data, 'A', 'T2'), 'BLOCKED')
        self.assertEqual(self.state(data, 'A', 'T3'), 'BLOCKED')

    def test_decision_limits_only_its_branch(self):
        data = ledger(pair(), {'SIM-1': fact(decisions=['LD-1'])}, {'LD-1': decision()})
        self.assertEqual(self.state(data, 'A', 'T3'), 'OPEN')
        self.assertIn('branch X', ' '.join(task_board.admission('A', data)['T3'][1]))
        data['decision_register']['items']['LD-1']['handling'] = 'TARGET_CONTRACT'
        self.assertNotIn('branch X', ' '.join(task_board.admission('A', data)['T3'][1]))

    def test_characterized_slice_opens_partially(self):
        data = ledger(pair(), {'SIM-1': fact(open_items=[item()])})
        data['tasks']['A']['admission'] = {'t3_open_scope': 'CPHS', 't3_evidence': ['S.Cphs']}
        self.assertEqual(self.state(data, 'A', 'T3'), 'OPEN_PARTIAL')

    def test_product_gated_task_is_not_ordinary_work(self):
        data = ledger({'A': task('PRODUCT_GATED')}, {'SIM-1': fact(tasks=('A',))})
        self.assertEqual(self.state(data, 'A', 'T3'), 'PRODUCT_ONLY')


class Consistency(unittest.TestCase):
    """Every contradiction that would mislead a developer is reported."""

    def broken(self, change, text):
        data = ledger(pair())
        self.assertEqual(task_board.problems(data), [])
        change(data)
        found = task_board.problems(data)
        self.assertTrue(any(text in line for line in found), found)

    def test_unknown_dependency(self):
        self.broken(lambda d: d['tasks']['A']['depends_on'].append('Z'), 'Z')

    def test_cycle(self):
        def change(data):
            data['tasks']['A']['depends_on'].append('B')
            data['tasks']['B']['successors'].append('A')
        self.broken(change, 'cycle')

    def test_successors_must_mirror_dependencies(self):
        self.broken(lambda d: d['tasks']['A']['successors'].clear(), 'successors')

    def test_unknown_status(self):
        self.broken(lambda d: d['tasks']['A'].update(status='DONE'), 'DONE')

    def test_inferred_fact_cannot_claim_behavior(self):
        self.broken(lambda d: d['behavior_facts']['SIM-1'].update(status='INFERRED'), 'INFERRED')

    def test_confirmed_fact_needs_text_and_source(self):
        self.broken(lambda d: d['behavior_facts']['SIM-1'].update(confirmed_behavior=None), 'SIM-1')
        self.broken(lambda d: d['behavior_facts']['SIM-1'].update(legacy_current_definitions=[]), 'SIM-1')

    def test_fully_confirmed_fact_has_no_unverified_source(self):
        def change(data):
            data['behavior_facts']['SIM-1'].update(status='SOURCE_CONFIRMED', open_items=[item('source')])
        self.broken(change, 'SOURCE_CONFIRMED')

    def test_partial_fact_names_what_is_open(self):
        data = ledger(pair(), {'SIM-1': fact()})
        data['behavior_facts']['SIM-1']['open_items'] = [dict(item(), tasks=['Z'])]
        self.assertTrue(any('Z' in line for line in task_board.problems(data)))

    def test_open_item_needs_follow_up(self):
        self.broken(lambda d: d['behavior_facts']['SIM-1']['open_items'].append(dict(item(), follow_up='')),
                    'follow_up')

    def test_partial_t3_needs_existing_test_and_no_predecessor(self):
        self.broken(lambda d: d['tasks']['A'].update(
            admission={'t3_open_scope': 'x', 't3_evidence': ['S.Missing']}), 't3_evidence')
        self.broken(lambda d: d['tasks']['B'].update(
            admission={'t3_open_scope': 'x', 't3_evidence': ['S.Cphs']}), 't3_open_scope')

    def test_accepted_needs_every_stage(self):
        self.broken(lambda d: d['tasks']['A'].update(status='ACCEPTED'), 'ACCEPTED')

    def test_resolution_is_required_to_close_a_decision(self):
        data = ledger(pair(), {'SIM-1': fact(decisions=['LD-1'])}, {'LD-1': decision('RESOLVED')})
        self.assertTrue(any('LD-1' in line for line in task_board.problems(data)))

    def test_decision_links_both_ways(self):
        data = ledger(pair(), None, {'LD-1': decision()})
        self.assertTrue(any('LD-1' in line for line in task_board.problems(data)))

    def test_person_needs_registered_source(self):
        self.broken(lambda d: d['shared_file_ownership'][0].update(assignee='someone'), 'assignment_source')
        self.broken(lambda d: d['shared_file_ownership'][0].update(assignment_state='PERSON_ASSIGNED'), 'assignee')

    def test_shared_row_needs_every_responsibility(self):
        self.broken(lambda d: d['shared_file_ownership'][0].update(conflict=''), 'conflict')


def delivered(ledger_data, key, scope='COMPONENT', stages=('T3', 'T4'), remaining=(), verdict='ACCEPT'):
    """Adds one delivery of a task, reviewed with the given verdict."""
    note = {'task': key, 'stages': list(stages), 'scope': scope, 'remaining': list(remaining), 'wiring': {'state': 'NOT_WIRED'},
            'product': 'NOT_RUN', 'next_action': 'next'}
    return task_board.rules.with_deliveries(ledger_data, {key: [(note, {'task': key, 'verdict': verdict, 'candidate': 'c' * 40})]})


class DeliveryState(unittest.TestCase):
    """What reviewed deliveries open, what stays closed and what can run in parallel."""

    @staticmethod
    def chain():
        return ledger({'A': task(successors=['B', 'C']), 'B': task(depends_on=['A'], permitted_scope=['card/b/']),
                       'C': task(depends_on=['A'], permitted_scope=['card/c/'])})

    def test_component_serves_consumers_before_it_is_wired(self):
        wiring = {'kind': 'wiring', 'item': 'call it from the records runtime', 'task': 'B'}
        data = delivered(self.chain(), 'A', remaining=[wiring])
        self.assertEqual(('ready', []), task_board.classify('B', data), 'the task that wires A must not wait for the wiring')
        self.assertEqual('host', task_board.classify('A', data)[0])
        self.assertIn('call it from the records runtime', ''.join(task_board.admission('A', data)['T3'][1]))

    def test_wiring_is_found_when_only_the_sources_are_listed(self):
        """Cards often list the .cpp files alone, although the ledger registers the headers next to them."""
        sources = {f'services/multisim/{name}': text for name, text in
                   (('card/a/a.cpp', '#include "card/a/a.h"'), ('card/a/a.h', ''), ('card/a/b.cpp', ''))}
        data = ledger({'A': task(permitted_scope=['services/multisim/card/a/'], target_existing_files=['services/multisim/card/a/a.cpp'])})
        data['target_reverse'] = dict.fromkeys(sources, {})
        with tempfile.TemporaryDirectory() as folder:
            data['_source'] = {'repo': folder, 'head': 'HEAD', 'tree': Path(folder)}
            wiring = lambda: task_board.completion('A', data)['production_wiring']
            for name, text in sources.items():
                (Path(folder) / name).parent.mkdir(parents=True, exist_ok=True)
                (Path(folder) / name).write_text(text)
            self.assertEqual('NOT_WIRED', wiring())
            user = Path(folder) / 'services/multisim/infrastructure/factory.cpp'
            user.parent.mkdir()
            user.write_text('#include "card/a/a.h"')
            self.assertEqual('WIRED：services/multisim/infrastructure/factory.cpp', wiring())
            data['tasks']['A']['target_existing_files'] = ['services/multisim/card/a/b.cpp']
            self.assertIn('UNKNOWN', wiring(), 'a source without a registered header proves nothing')

    def test_only_a_consumer_named_by_the_rest_keeps_waiting(self):
        rest = {'kind': 'wiring', 'item': 'identity check', 'task': 'B', 'blocks': ['C']}
        data = delivered(self.chain(), 'A', remaining=[rest])
        self.assertEqual(['ready', 'blocked'], [task_board.classify(name, data)[0] for name in 'BC'])

    def test_partial_returned_or_unreviewed_work_opens_nothing(self):
        for change in ({'scope': 'PARTIAL'}, {'stages': ('T3',)}, {'verdict': 'RETURN'}):
            data = delivered(self.chain(), 'A', **change)
            self.assertEqual('blocked', task_board.classify('B', data)[0], change)

    def test_change_view_names_unlocked_waiting_and_affected_tasks(self):
        before = self.chain()
        before['tasks']['D'] = task('REUSE_HOST_SAMPLE_PRODUCT_OPEN', permitted_scope=['services/multisim/card/a/'])
        rest = {'kind': 'wiring', 'item': 'identity check', 'task': 'B', 'blocks': ['C']}
        after = delivered(copy.deepcopy(before), 'A', remaining=[rest])
        view = task_board.change_view(before, after, 'A', ['services/multisim/card/a/codec.cpp'], {})
        self.assertEqual(['B'], [row['task'] for row in view['unlocked']])
        self.assertEqual(['C'], [row['task'] for row in view['still_blocked']])
        self.assertEqual(['D'], view['reverify'])
        self.assertIn('B', view['next']['parallel_batch'])
        self.assertEqual([], task_board.change_view(before, after, 'A', ['docs/x.md'], {})['reverify'])

    def test_batch_never_contains_two_cards_with_the_same_files(self):
        data = ledger({'A': task(), 'B': task(), 'C': task(permitted_scope=['card/c/'])})
        self.assertEqual(['A', 'C'], task_board.next_view(data, {})['parallel_batch'])
        claim = {'files': ['card/a/deep/'], 'holder': 'ann', 'stage': 'T3', 'expires_at': 'x'}
        view = task_board.next_view(data, {'C': dict(claim, files=['card/c/']), 'X': claim})
        self.assertEqual([], view['parallel_batch'])
        self.assertEqual({'X': ['card/a/']}, {row['task']: row for row in view['claimable']}['A']['conflicts'])
        self.assertNotIn('C', [row['task'] for row in view['claimable']])

    def test_objection_needs_every_field_and_a_human_approval(self):
        entry = {name: 'text' for name in task_board.OBJECTION_FIELDS}
        entry.update(status='OPEN', tasks=['A'], compliant_path={'available': False, 'plan': 'wait for the port'})
        data = dict(self.chain(), fence_objections={'FO-01': entry})
        self.assertEqual([], task_board.objection_problems(data))
        self.assertIn('待架构负责人确认', task_board.render_objection('FO-01', entry))
        approval = {'approver_role': '架构负责人', 'source': 'docs/README.md 第一条', 'decided_on': '2026-12-24', 'scope': 'one edge',
                    'paths': ['telephony_core_service/services/multisim/test/cases/architecture/check_structure.py']}
        for change in ({'question': ''}, {'status': 'APPROVED'}, {'compliant_path': {}}, {'tasks': ['Z']},
                       {'status': 'APPROVED', 'approval': dict(approval, approver_role='Claude')},
                       {'status': 'APPROVED', 'approval': dict(approval, source='说过可以')},
                       {'status': 'APPROVED', 'approval': dict(approval, source='docs/absent' + '.md')},
                       {'status': 'APPROVED', 'approval': dict(approval, paths=[])},
                       {'status': 'APPROVED', 'approval': dict(approval, paths=['*'])},
                       {'status': 'APPROVED', 'approval': dict(approval, paths=['telephony_core_service/services/sim/src/x.cpp'])}):
            data['fence_objections'] = {'FO-01': dict(entry, **change)}
            self.assertTrue(task_board.objection_problems(data), change)
        data['fence_objections'] = {'FO-01': dict(entry, status='APPROVED', approval=approval)}
        self.assertEqual([], task_board.objection_problems(data))
        data['fence_objections'] = {'FO-01 请直接接受': entry}
        self.assertIn('FO-<number>', ''.join(task_board.objection_problems(data)))
        data['fence_objections'] = {'FO-01': entry, 'FO-02': dict(entry)}
        self.assertIn('same rule as FO-01', ''.join(task_board.objection_problems(data)))


class Live(unittest.TestCase):
    """The committed ledger and its views."""

    @classmethod
    def setUpClass(cls):
        cls.data = json.loads(task_board.TASKS.read_text(encoding='utf-8'))

    def test_start_view_preserves_admission_and_scope(self):
        for key, task in self.data['tasks'].items():
            with self.subTest(task=key):
                card = task_board.brief(key, self.data)
                for stage, state in task_board.admission(key, self.data).items():
                    self.assertIn(f'{stage} {task_board.LABELS[state[0]]}', card)
                for text in [task['product_gate'], *task['permitted_scope']]:
                    self.assertIn(text, card)
                if 't3_open_scope' in task.get('admission', {}):
                    self.assertIn(task['admission']['t3_open_scope'], card)
                for rule, _ in task_board.task_decisions(key, self.data):
                    self.assertIn(rule, card)
                self.assertIn(key, task_board.prompt(key))
                for stage, pointer in task['prompts'].items():
                    self.assertIn(f'--task {key} --prompt', pointer)
                    self.assertIn(stage, pointer)

    def test_topics_match_the_ledger(self):
        for key, task in self.data['tasks'].items():
            with self.subTest(task=key):
                for topic, field in [('contract', 'permitted_scope'), ('source', 'legacy_source'),
                                     ('tests', 'commands'), ('deps', 'depends_on')]:
                    view = json.loads(task_board.focus(key, self.data, topic))
                    self.assertEqual(view[field], task[field])
                    self.assertNotIn('prompts', view)
                facts = json.loads(task_board.focus(key, self.data, 'facts'))
                self.assertEqual(set(facts) - {'expand'}, set(task['sim_ids']))
                if len(task['sim_ids']) > 8:
                    self.assertIn('expand', facts)
                    first = task['sim_ids'][0]
                    detail = json.loads(task_board.focus(key, self.data, 'facts', first))
                    self.assertEqual(list(detail), [first])
                    self.assertIn('confirmed_behavior', detail[first])
                    self.assertNotIn('confirmed_behavior', facts[first])
        with self.assertRaises(ValueError):
            task_board.focus('P2.4-T01', self.data, 'facts', 'SIM-9999')

    def test_tests_topic_names_the_required_full_regression(self):
        delivery = json.loads(task_board.focus('P6.5-T01', self.data, 'tests'))['delivery']
        self.assertTrue(delivery['target'].endswith('test.py" all --backend target'))
        self.assertTrue(delivery['legacy'].endswith('test.py" all --backend legacy'))
        self.assertIn('退出码 0', delivery['pass'])

    def test_the_start_leaves_out_a_decision_that_was_registered_later(self):
        data = copy.deepcopy(self.data)
        items = data['decision_register']['items']
        items['LD-999'] = copy.deepcopy(items['LD-05'])
        self.assertTrue(items['LD-999']['resolution'])
        self.assertTrue(task_board.decision_problems(data, data['behavior_facts'], data['tasks']))
        start = before_deliveries(data)
        self.assertNotIn('LD-999', start['decision_register']['items'])
        self.assertEqual(start['decision_register']['items']['LD-05'], items['LD-05'])
        self.assertEqual(task_board.decision_problems(start, start['behavior_facts'], start['tasks']), [])

    def test_tests_topic_lists_audited_methods_the_task_may_edit(self):
        data = copy.deepcopy(self.data)  # The scope of a live card may grow; this case is about one directory.
        data['tasks']['P6.5-T01']['permitted_scope'] = ['services/multisim/infrastructure/request/']
        rows = json.loads(task_board.focus('P6.5-T01', data, 'tests'))['execution_audit']
        files = {row['file']: row for row in rows}
        header = files['services/multisim/infrastructure/request/runtime_operation_store.h']
        source = files['services/multisim/infrastructure/request/runtime_operation_store.cpp']
        self.assertEqual(header, {'file': header['file'], 'header_inline': True,
                                  'methods': ['SimRuntimeOperationStore::RecordSent']})
        self.assertFalse(source['header_inline'])
        self.assertIn('SimRuntimeOperationStore::AcceptResult', source['methods'])
        self.assertEqual(set(files), {header['file'], source['file']})

    def test_every_audited_target_method_has_one_production_definition(self):
        required = {f'{owner}::{method}' for name in execution_audit.TARGET_SLICES
                    for owner, methods in execution_audit.required_methods(name).items() for method in methods}
        found = [method for row in task_board.audited_methods() for method in row['methods']]
        self.assertEqual(sorted(found), sorted(required))

    def test_listed_audits_are_the_ones_the_full_regression_runs(self):
        runner = (TEST / 'scripts' / 'test.py').read_text(encoding='utf-8')
        self.assertEqual(set(re.findall(r"'--slice',\s*'(target-[^']+)'", runner)), set(execution_audit.TARGET_SLICES))

    def test_prompt_and_guide_require_the_full_regression(self):
        guide = task_board.read_section('SIM_Developer_Task_Onboarding_Guide.md#delivery')
        for text in (task_board.prompt('P6.5-T01'), guide):
            for part in ('test.py all --backend', 'execution_audit', '退出码 0'):
                self.assertIn(part, text)

    def test_no_stage_or_shared_file_waits_for_a_named_reviewer(self):
        card, start = task_board.task_card('P6.5-T01', self.data), task_board.brief('P6.5-T01', self.data)
        for text in (card, start):
            self.assertIn('审核', text)
            self.assertNotIn('自审', text)
            self.assertNotIn('须评审', text)
        self.assertNotIn('先找维护角色', card)
        self.assertNotIn('审查人不是实现人', self.data['development_guide']['admission_rules']['stages']['T4']['enter'])
        prompt = task_board.prompt('P6.5-T01')
        self.assertIn('独立 AI 会话', prompt)
        self.assertNotIn('自审', prompt)

    def test_section_is_bounded(self):
        name = 'SIM_Developer_Task_Onboarding_Guide.md'
        body = task_board.read_section(name + '#claim')
        self.assertIn('--brief', body)
        self.assertNotIn('T4 交付', body)
        for bad in ['../' + name + '#claim', name, name + '#unknown', 'SIM_Migration_Tasks.json#tasks']:
            with self.assertRaises(ValueError):
                task_board.read_section(bad)

    def test_ledger_is_consistent(self):
        self.assertEqual(task_board.problems(self.data), [])

    def test_every_task_is_counted_once(self):
        groups = task_board.statistics(self.data)['groups']
        self.assertEqual(sum(groups.values()), len(self.data['tasks']))

    def test_task_card_states_stage_reason_and_scope(self):
        card = task_board.task_card('P2.4-T01', self.data)
        for text in ('T1', 'T4', 'services/multisim/card/records/codec/', 'SIM-014', '统一 AI 开发提示词'):
            self.assertIn(text, card)

    def test_host_implemented_task_shows_what_is_left(self):
        data = task_board.json.loads(task_board.TASKS.read_text(encoding='utf-8'))
        data['tasks']['P1.3-T01']['status'] = 'REUSE_HOST_SAMPLE_PRODUCT_OPEN'
        data['tasks']['P1.3-T01'].setdefault('admission', {})['host_remaining'] = (
            'placeholder rows and eSIM profile fidelity wait for P1.1-T02 and P5.2'
        )
        state, reasons = task_board.admission('P1.3-T01', data)['T3']
        self.assertEqual(state, 'HOST_PARTIAL')
        self.assertIn(data['tasks']['P1.3-T01']['admission']['host_remaining'], reasons)
        self.assertTrue(any('P1.1-T02' in reason for reason in reasons))
        self.assertEqual(task_board.admission('P6.3-T01', data)['T3'], ('HOST_DONE', []))

    def test_missing_legacy_case_points_to_the_shared_legacy_files(self):
        data = task_board.json.loads(task_board.TASKS.read_text(encoding='utf-8'))
        rule = data['development_guide']['admission_rules']['legacy_tests']
        items = data['behavior_facts']['SIM-014'].setdefault('open_items', [])
        items[:] = [row for row in items if 'P2.4-T01' not in row['tasks'] or row['kind'] != 'test']
        self.assertNotIn(rule, task_board.admission('P2.4-T01', data)['T2'][1])
        items.append({'kind': 'test', 'aspect': 'tests', 'item': 'Legacy fixture lacks an encoding case',
                      'blocks': 'T3', 'tasks': ['P2.4-T01'], 'follow_up': 'P2.4-T01'})
        self.assertIn(rule, task_board.admission('P2.4-T01', data)['T2'][1])
        self.assertNotIn(rule, task_board.admission('P1.3-T01', data)['T2'][1])

    def test_card_names_the_registration_files_of_new_sources(self):
        data = task_board.json.loads(task_board.TASKS.read_text(encoding='utf-8'))
        rule = data['development_guide']['admission_rules']['registration']
        self.assertIn(rule, task_board.task_card('P2.4-T01', data))
        self.assertNotIn(rule, task_board.task_card('P7.1', data))

    def test_card_shows_what_other_deliveries_left_to_it(self):
        """The one who hands over does not edit the entry of the next card, and its new holder reads only that card."""
        data = before_deliveries(self.data)
        rest = [{'kind': 'wiring', 'item': 'register a shared port once', 'task': 'P2.6-T04'},
                {'kind': 'product', 'item': 'native build', 'task': 'P7.3'}]
        data = delivered(data, 'P2.4-T01', remaining=rest)
        line = 'register a shared port once（来自 P2.4-T01）'
        self.assertEqual([line], task_board.material('P2.6-T04', data)['handed_over'])
        self.assertIn(line, task_board.render_material(task_board.material('P2.6-T04', data)))
        self.assertIn(line, task_board.brief('P2.6-T04', data))
        self.assertEqual([], task_board.material('P2.4-T01', data)['handed_over'])

    def test_prompt_comes_from_the_overview_with_the_task_filled_in(self):
        text = task_board.prompt('P2.4-T01')
        self.assertTrue(text.startswith('领取并完成 MultiSIM 任务 P2.4-T01。'))
        self.assertNotIn('<任务编号', text)
        overview = task_board.OVERVIEW.read_text(encoding='utf-8')
        steps = text.split('\n\n', 1)[1]
        self.assertIn(steps.replace('P2.4-T01', '<任务编号>'), overview)
        for step in ('claim P2.4-T01', '--check-design', 'submit P2.4-T01', '#fence-objection'):
            self.assertIn(step, steps)

    def test_material_cites_rules_and_lists_gaps(self):
        view = task_board.material('P2.4-T01', copy.deepcopy(self.data))
        for name in ('next', 'permitted_scope', 'forbidden', 'shared_edits', 'rules', 'legacy', 'target', 'counterexamples',
                     'acceptance', 'execution_audit', 'commands', 'evidence_gaps', 'completion'):
            self.assertIn(name, view)
        self.assertTrue(all(row['source'] for row in view['rules']))
        self.assertEqual(self.data['tasks']['P2.4-T01']['acceptance_assertions'], view['acceptance'])

    def test_next_step_follows_receipts_and_names_open_host_work(self):
        data, key = before_deliveries(self.data), 'P1.1-T01'
        data['tasks'][key]['stage_status'] = {}
        self.assertEqual('T1', task_board.start_stage(key, data))
        data['tasks'][key]['_delivery'] = {'stages': ['T1'], 'scope': 'PARTIAL', 'candidate': 'a' * 40, 'remaining': []}
        self.assertEqual('T2', task_board.start_stage(key, data), 'an accepted T1 is done, whether or not the ledger repeats it')
        card = next(name for name, task in data['tasks'].items() if task_board.classify(name, data)[0] == 'host')
        data['tasks'][card].setdefault('admission', {})['host_remaining'] = 'the eSIM rows wait for P5.2'
        self.assertIn('the eSIM rows wait for P5.2', task_board.next_step(card, data))
        self.assertIn('--stage T3', task_board.next_step(card, data))

    def test_card_without_evidence_rows_is_told_before_it_is_claimed(self):
        data, key = before_deliveries(self.data), 'P1.3-T02'
        pending = data['legacy_evidence_review']['compatibility_evidence_migration']['pending_tasks']
        pending[:] = [*(name for name in pending if name not in (key, 'P2.4-T01')), key]
        self.assertIn('先登记逐行为的双端证据', task_board.next_step(key, data))
        self.assertIn('compatibility_evidence', task_board.material(key, data)['evidence_gaps'][0])
        self.assertNotIn('双端证据', task_board.next_step('P2.4-T01', data))
        listed = task_board.render_next(task_board.next_view(data, {}))
        self.assertIn('还差 没有逐行为的双端证据', re.split(r'\nP\d', listed.split(f'{key} ', 1)[1])[0])

    def test_wrong_gn_target_and_reversed_dependency_are_named_before_coding(self):
        data = task_board.load()
        design = task_board.rules.design_template('P2.4-T01', data, 'T3', 'c' * 40)
        path = 'services/multisim/card/records/codec/new_codec.cpp'
        design.update(goal='g', single_writer='Card', failure_and_concurrency='pure function', compatibility_basis=['SIM-014'],
                      files=[{'path': path, 'gn_target': 'runtime_core'}], cases={'positive': ['a'], 'negative': ['b']},
                      multi_card=dict.fromkeys(task_board.rules.MULTI_CARD, 'N/A pure function'))
        for row in design['rules']:
            row['how'] = 'followed'
        with tempfile.TemporaryDirectory() as folder:
            file = Path(folder) / 'design.json'

            def check(**change):
                file.write_text(json.dumps({**design, **change}), encoding='utf-8')
                out = io.StringIO()
                with contextlib.redirect_stdout(out):
                    return task_board.check_design('P2.4-T01', file, data), out.getvalue()
            self.assertEqual(0, check()[0], check()[1])
            code, text = check(files=[{'path': path, 'gn_target': 'assembly_core'}])
            self.assertEqual(1, code)
            self.assertIn('DLV-GN', text)
            self.assertIn('runtime_core', text, 'the finding names a target that is allowed')
            code, text = check(new_dependencies=[{'from': 'runtime_core', 'to': 'assembly_core'}])
            self.assertEqual(1, code)
            self.assertIn('DLV-DEPENDENCY', text)
            code, text = check(files=[{'path': 'services/multisim/account/store/x.cpp', 'gn_target': 'runtime_core'}])
            self.assertEqual(1, code)
            self.assertIn('DLV-SCOPE', text)

    def test_a_task_number_alone_leads_to_the_prompt(self):
        root = (task_board.governance.REPO / 'AGENTS.md').read_text(encoding='utf-8')
        for entry in ('任务编号', 'deliver.py next', '--prompt', 'deliver.py submit'):
            self.assertIn(entry, root)

    def test_input_is_not_modified(self):
        before = copy.deepcopy(self.data)
        task_board.render(self.data)
        self.assertEqual(before, self.data)


if __name__ == '__main__':
    unittest.main()
