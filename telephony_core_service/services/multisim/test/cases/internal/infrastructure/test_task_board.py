#!/usr/bin/env python3
"""Admission derivation and consistency rules of the migration task ledger."""
import copy
import json
import re
import sys
import unittest
from pathlib import Path

TEST = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(TEST / 'scripts'))
import audit_replacement_execution as execution_audit  # noqa: E402
import task_board  # noqa: E402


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

    def test_tests_topic_lists_audited_methods_the_task_may_edit(self):
        rows = json.loads(task_board.focus('P6.5-T01', self.data, 'tests'))['execution_audit']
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
            self.assertIn('自审', text)
            self.assertNotIn('须评审', text)
        self.assertNotIn('先找维护角色', card)
        self.assertNotIn('审查人不是实现人', self.data['development_guide']['admission_rules']['stages']['T4']['enter'])
        self.assertNotIn('独立审查', task_board.prompt('P6.5-T01'))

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

    def test_prompt_comes_from_the_overview_with_the_task_filled_in(self):
        text = task_board.prompt('P2.4-T01')
        self.assertTrue(text.startswith('请在当前仓库执行 SIM 多卡迁移任务 P2.4-T01。'))
        self.assertNotIn('<任务编号>', text)
        self.assertTrue(text.replace('P2.4-T01', '<任务编号>') in task_board.OVERVIEW.read_text(encoding='utf-8'))

    def test_input_is_not_modified(self):
        before = copy.deepcopy(self.data)
        task_board.render(self.data)
        self.assertEqual(before, self.data)


if __name__ == '__main__':
    unittest.main()
