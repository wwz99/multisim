#!/usr/bin/env python3
"""Derives task admission from the migration task JSON, checks the ledger and generates the claimable-task view."""

import argparse
import fnmatch
import functools
import json
import re
import sys
from collections import Counter
from pathlib import Path

import audit_replacement_execution as execution_audit
import decision_governance as governance
import delivery_rules as rules

COMPONENT = Path(__file__).resolve().parents[4]
TASKS = COMPONENT / 'docs' / 'SIM_Migration_Tasks.json'
VIEW = COMPONENT / 'docs' / 'SIM_Claimable_Tasks.md'
RISKS = COMPONENT / 'docs' / 'SIM_AI_Decision_and_Risk_Record.md'
OVERVIEW = COMPONENT / 'docs' / 'SIM_Migration_Overview.md'
DELIVERIES = COMPONENT / 'docs' / 'deliveries'
HOST_DONE = 'REUSE_HOST_SAMPLE_PRODUCT_OPEN'
STAGES = ('T1', 'T2', 'T3', 'T4')
GROUPS = (
    ('ready', '可以领取，没有未满足的前置', '可以领取 T1 和 T2。能否修改 Target 生产代码看 T3 一列，具体缺项见表后清单。'),
    ('blocked', '前置未满足', '现在可以做 T1 和 Legacy 刻画。Target 侧测试和生产代码要等列出的前置。'),
    ('host', 'Host 已实现，等待验收', '不重复开发已有部分。剩余工作是表中所列余项、前置收口后的复核、T4 独立审核和产品证据。'),
    ('product', '受产品门禁约束', '不作为普通开发任务领取，只准备任务允许的证据。'),
    ('accepted', '整卡已验收', '全部适用验收条件都有证据。'),
)
LABELS = {
    'OPEN': '可以开始', 'OPEN_PARTIAL': '部分可以开始', 'AFTER_T2': '先完成本卡 T2', 'BLOCKED': '不能开始',
    'LEGACY_ONLY': '只做 Legacy 刻画', 'HOST_DONE': 'Host 已实现', 'HOST_PARTIAL': 'Host 部分实现', 'COMPONENT_DONE': '组件已实现',
    'PRODUCT_ONLY': '仅限产品验证', 'EVIDENCE_ONLY': '只准备证据', 'REVIEW_READY': '可以送独立审核',
    'AFTER_T3': '等 T3 交付', 'RECORDED': '已有审查记录', 'ACCEPTED': '已验收',
}
FACT_TEXT_REQUIRED = {'SOURCE_CONFIRMED', 'TEST_CONFIRMED', 'APPROVED_CONTRACT', 'SOURCE_CONFIRMED_PARTIAL',
                      'DECISION_REQUIRED'}
SHARED_FIELDS = ('paths', 'business_owner', 'editors', 'maintainer_role', 'approval', 'reviewer_role',
                 'test_gate_maintainer_role', 'gate', 'conflict')


def overlaps(path, pattern):
    """Returns whether a task path and a shared path cover the same files."""
    path, pattern = path.rstrip('/'), pattern.rstrip('/')
    if any(mark in pattern for mark in '*?['):
        return (fnmatch.fnmatch(path, pattern) or fnmatch.fnmatch(path + '/x', pattern) or
                pattern.startswith(path + '/'))
    return path == pattern or path.startswith(pattern + '/') or pattern.startswith(path + '/')


def shared_rows(task, ownership):
    """Lists the shared registrations a task may edit and those it only reads."""
    scope = task.get('permitted_scope', [])
    reads = [path for path in task.get('target_existing_files', []) if not any(overlaps(path, own) for own in scope)]

    def touched(paths):
        return [row for row in ownership if any(overlaps(path, shared) for path in paths for shared in row['paths'])]
    editable = touched(scope)
    return editable, [row for row in touched(reads) if row not in editable]


def plain(data):
    """Returns the ledger without the derived delivery states."""
    data = {name: value for name, value in data.items() if name != '_source'}
    return {**data, 'tasks': {key: {name: value for name, value in task.items() if name != '_delivery'}
                              for key, task in data['tasks'].items()}}


def load():
    """Reads the ledger of this checkout together with its accepted deliveries."""
    return rules.with_deliveries(json.loads(TASKS.read_text(encoding='utf-8')), rules.read_deliveries(DELIVERIES))


def reviewed(task):
    """Returns the accepted delivery that completes a card on the Host, as a component or wired, or an empty value."""
    state = task.get('_delivery') or {}
    return state if state.get('scope') in ('COMPONENT', 'HOST') and 'T4' in state['stages'] else {}


def satisfied(task_id, tasks, seen=(), consumer=None):
    """
    Returns whether a predecessor and, transitively, all of its own predecessors offer what a consumer needs.

    A verified component serves its consumers before production calls it, so the task that wires it never waits for
    its own work. Only a consumer that a remaining item names under blocks keeps waiting.
    """
    task = tasks[task_id]
    partial = (task.get('admission') or {}).get('host_remaining')
    state = reviewed(task)
    waits = any(consumer in (row.get('blocks') or []) for row in state.get('remaining', []))
    done = task['status'] in (HOST_DONE, 'ACCEPTED') and not partial or state and not waits
    return bool(done) and all(satisfied(dep, tasks, seen + (task_id,), task_id) for dep in task['depends_on'] if dep not in seen)


def uses_card_review(task_id, data):
    """A direct development edge only. Never promote the component to whole-task acceptance."""
    policy = governance.delegation(data)
    if (task_id not in policy.get('component_consumers', [])
            or governance.route(data, 'LD-27').get('mode') != 'ENGINEERING'):
        return False
    card = data['tasks'].get('P2.1-T01', {})
    review = COMPONENT / policy['component_review']
    return (governance.reviewed_card_slice(card)
            and review.is_file() and 'Card 组件 T4 PASS' in review.read_text(encoding='utf-8')
            and review.with_name('t4-rereview-evidence.tar.gz').is_file())


def classify(task_id, data):
    """Returns the view group and blocking predecessors of one task."""
    tasks = data['tasks']
    task = tasks[task_id]
    fixed = {'PRODUCT_GATED': 'product', HOST_DONE: 'host', 'ACCEPTED': 'accepted'}.get(task['status'])
    fixed = fixed or ('host' if reviewed(task) else None)
    if fixed:
        return fixed, []
    blockers = [dep for dep in task['depends_on'] if not satisfied(dep, tasks, consumer=task_id)
                and not (dep == 'P2.1-T01' and uses_card_review(task_id, data))]
    return ('blocked' if blockers else 'ready'), blockers


def task_items(task_id, data):
    """Lists (fact id, open item) pairs that the task is responsible for."""
    facts = data['behavior_facts']
    return [(key, entry) for key in data['tasks'][task_id].get('sim_ids', []) if key in facts
            for entry in facts[key].get('open_items', []) if task_id in entry['tasks']]


def task_decisions(task_id, data):
    """Lists the register entries that name the task."""
    return [(key, entry) for key, entry in data['decision_register']['items'].items() if task_id in entry['tasks']]


def admission(task_id, data):
    """Derives the state and the reasons of every stage of one task."""
    tasks = data['tasks']
    task = tasks[task_id]
    group, waiting = classify(task_id, data)
    items = task_items(task_id, data)
    later = [f"{key} {entry['item']}（{entry['follow_up']}）" for key, entry in items if entry['blocks'] == 'T4']
    record = (task.get('stage_status') or {}).get('T4', 'NOT_RUN')
    state = task.get('_delivery') or {}
    if 'T4' in state.get('stages', []):
        record = f"独立审核已接受 {state['candidate'][:12]}"
    final = ('RECORDED', [record] + later) if record != 'NOT_RUN' else ('AFTER_T3', later)
    if group == 'product':
        gate = [str(task.get('product_gate'))]
        return {'T1': ('EVIDENCE_ONLY', []), 'T2': ('EVIDENCE_ONLY', []), 'T3': ('PRODUCT_ONLY', gate),
                'T4': ('PRODUCT_ONLY', gate)}
    if group in ('host', 'accepted'):
        state = 'HOST_DONE' if group == 'host' else 'ACCEPTED'
        remaining = (task.get('admission') or {}).get('host_remaining')
        left = [remaining] if remaining else []
        left += [f"{row['item']}（{row.get('task') or '待登记'}）" for row in reviewed(task).get('remaining', [])]
        early = [dep for dep in task['depends_on'] if not satisfied(dep, tasks, consumer=task_id)]
        left += [f"前置 {'、'.join(early)} 收口后复核本任务用例"] if early else []
        if group == 'host' and record == 'NOT_RUN':
            final = ('AFTER_T3' if remaining else 'REVIEW_READY', later)
        return {'T1': (state, []), 'T2': (state, []), 'T3': ('HOST_PARTIAL' if remaining else state, left), 'T4': final}

    inferred = [key for key in task.get('sim_ids', []) if data['behavior_facts'][key]['status'] == 'INFERRED']
    unknown = [f'{key} 仍是推断，先在 T1 用源码证实' for key in inferred]
    own = [f"{key} {entry['item']}（本任务补齐）" for key, entry in items
           if entry['blocks'] == 'T3' and entry['kind'] != 'external']
    outside = [f"{key} {entry['item']}（{entry['follow_up']} 提供）" for key, entry in items
               if entry['blocks'] == 'T3' and entry['kind'] == 'external']
    before = [f'前置 {dep} 或它的上游未在 Host 完成' for dep in waiting]
    branches = [f"{key} {entry['title']}：{entry['blocks']}，保持原样并登记提案"
                for key, entry in task_decisions(task_id, data) if entry['handling'] == 'DECISION_REQUIRED'
                 and not entry.get('resolution') and not governance.delegated(data, key)]
    extra = task.get('admission') or {}
    if before or unknown or outside:
        third = 'BLOCKED'
    elif extra.get('t3_done_scope'):
        third = 'COMPONENT_DONE'
    elif not own:
        third = 'OPEN'
    else:
        third = 'OPEN_PARTIAL' if extra.get('t3_open_scope') else 'AFTER_T2'
    scope = [text for text in (extra.get('t3_done_scope'), extra.get('t3_open_scope')) if text]
    second = 'BLOCKED' if unknown else ('LEGACY_ONLY' if waiting else 'OPEN')
    legacy_tests = data['development_guide'].get('admission_rules', {}).get('legacy_tests')
    placement = [legacy_tests] if legacy_tests and any(entry['kind'] == 'test' for _, entry in items) else []
    return {'T1': ('OPEN', []), 'T2': (second, unknown + placement),
            'T3': (third, scope + before + unknown + outside + own + branches), 'T4': final}


def problems(data):
    """Returns every contradiction in the ledger that would mislead a developer."""
    tasks, facts = data['tasks'], data['behavior_facts']
    return (dependency_problems(tasks) + task_problems(data) + fact_problems(data, facts, tasks) +
            decision_problems(data, facts, tasks) + responsibility_problems(data) + objection_problems(data) +
            rules.record_problems(rules.read_deliveries(DELIVERIES)) +
            [f"{row['rule']} {row['message']}" for row in governance.consistency(data)])


def dependency_problems(tasks):
    """Checks that the dependency graph is closed, mirrored and acyclic."""
    found = []
    for key, task in tasks.items():
        found += [f'{key}: unknown dependency {dep}' for dep in task['depends_on'] if dep not in tasks]
        expected = {other for other, row in tasks.items() if key in row['depends_on']}
        if set(task['successors']) != expected:
            found.append(f'{key}: successors differ from depends_on of {sorted(set(task["successors"]) ^ expected)}')
        found += [f'{key}: parallel_candidates is not mutual with {other}'
                  for other in task.get('parallel_candidates', [])
                  if other not in tasks or key not in tasks[other].get('parallel_candidates', [])]
    rest = {key: {dep for dep in task['depends_on'] if dep in tasks} for key, task in tasks.items()}
    while True:
        free = {key for key, deps in rest.items() if not deps}
        if not free:
            break
        rest = {key: deps - free for key, deps in rest.items() if key not in free}
    if rest:
        found.append(f'dependency cycle among {sorted(rest)}')
    return found


def task_problems(data):
    """Checks task states against the evidence they need."""
    found = []
    statuses = data['development_guide']['status_definitions']
    facts = data['behavior_facts']
    for key, task in data['tasks'].items():
        if task['status'] not in statuses:
            found.append(f"{key}: status {task['status']} is not defined")
        found += [f'{key}: {fact} does not list this task' for fact in task.get('sim_ids', [])
                  if key not in facts.get(fact, {}).get('task_ids', [])]
        stages = task.get('stage_status') or {}
        if task['status'] == 'ACCEPTED' and (
                any(stages.get(stage, 'NOT_RUN') == 'NOT_RUN' for stage in STAGES) or task_items(key, data)):
            found.append(f'{key}: ACCEPTED needs T1 to T4 records and no open item')
        extra = task.get('admission') or {}
        if extra.get('t3_open_scope'):
            if classify(key, data)[0] != 'ready' and not reviewed(task):
                found.append(f'{key}: t3_open_scope needs satisfied predecessors')
            known = {test['case'] for fact in task.get('sim_ids', []) if fact in facts
                     for test in facts[fact].get('existing_tests', [])}
            if not extra.get('t3_evidence') or not set(extra['t3_evidence']) <= known:
                found.append(f'{key}: t3_evidence must name registered tests of its facts')
    return found


def fact_problems(data, facts, tasks):
    """Checks that a fact claims no more than its evidence."""
    found = []
    review = data['legacy_evidence_review']
    for key, fact in facts.items():
        if fact['status'] not in review['status_definitions']:
            found.append(f"{key}: status {fact['status']} is not defined")
        if fact['status'] == 'INFERRED' and fact.get('confirmed_behavior'):
            found.append(f'{key}: INFERRED fact must not carry confirmed_behavior')
        if fact['status'] in FACT_TEXT_REQUIRED and not (
                fact.get('confirmed_behavior') and fact.get('legacy_current_definitions')):
            found.append(f'{key}: confirmed fact needs behavior text and Legacy definitions')
        for entry in fact.get('open_items', []):
            name = f"{key}: open item '{entry.get('item')}'"
            if fact['status'] == 'SOURCE_CONFIRMED' and entry['kind'] in ('source', 'external'):
                found.append(f'{name} contradicts SOURCE_CONFIRMED')
            if entry['kind'] not in review['open_item_kinds'] or entry['aspect'] not in review['aspects']:
                found.append(f'{name} has an undefined kind or aspect')
            if entry['blocks'] not in ('T3', 'T4') or not entry.get('follow_up'):
                found.append(f'{name} needs blocks T3 or T4 and a follow_up')
            found += [f'{name} names unrelated task {task}' for task in entry['tasks']
                      if task not in fact['task_ids'] or task not in tasks]
    return found


def decision_problems(data, facts, tasks):
    """Checks that decisions are linked both ways and only closed with a resolution."""
    found = []
    register = data['decision_register']
    for key, entry in register['items'].items():
        if entry['handling'] not in register['handling_definitions'] and not entry.get('resolution'):
            found.append(f"{key}: handling {entry['handling']} needs a resolution")
        found += [f'{key}: unknown task {task}' for task in entry['tasks'] if task not in tasks]
        found += [f'{key}: {fact} does not reference it' for fact in entry['facts']
                  if key not in facts.get(fact, {}).get('decisions', [])]
        found += [f'{key}: {field} is empty' for field in ('finding', 'recommendation', 'decider_role', 'blocks')
                  if not entry.get(field)]
    for fact_id, fact in facts.items():
        found += [f'{fact_id}: decision {key} does not reference it' for key in fact.get('decisions', [])
                  if fact_id not in register['items'].get(key, {}).get('facts', [])]
    return found


def responsibility_problems(data):
    """Checks shared-file rows, person assignment and milestone separation."""
    found = []
    for row in data['shared_file_ownership']:
        name = f"shared files {row.get('files') or row['paths']}"
        found += [f'{name}: {field} is empty' for field in SHARED_FIELDS if not row.get(field)]
        if row.get('assignee') and not row.get('assignment_source'):
            found.append(f'{name}: assignee needs assignment_source')
        if (row['assignment_state'] == 'PERSON_ASSIGNED') != bool(row.get('assignee')):
            found.append(f'{name}: assignment_state and assignee disagree')
    # Roles are review angles. A status that waits for named persons would stop every shared change.
    if data['shared_file_governance']['assignment_status'] != 'NOT_REQUIRED':
        found.append('shared_file_governance: shared changes must not wait for named persons')
    state = data.get('project_state')
    if state:
        found += [f"milestone {row['id']} differs from project_state.{row['dimension']}"
                  for row in data['milestones'] if state.get(row['dimension']) != row['id']]
    return found


OBJECTION_FIELDS = ('status', 'tasks', 'rule', 'source', 'scenario', 'impact', 'compliant_path', 'proposal', 'alternatives',
                    'scope_and_risk', 'meanwhile', 'question', 'raised_on')


def objection_template(task_id):
    """Starts a fence objection. It changes no rule; work that the current rules allow goes on."""
    entry = dict.fromkeys(OBJECTION_FIELDS, '')
    entry.update(status='OPEN', tasks=[task_id], compliant_path={'available': True, 'plan': '', 'cost': ''}, approval=None)
    return entry


def objection_problems(data):
    """Checks fence objections: complete, not duplicated and approved only with a source that can be opened."""
    found, open_rules = [], {}
    for key, row in (data.get('fence_objections') or {}).items():
        if not re.fullmatch(r'FO-\d{2,4}', key):
            found.append(f'fence_objections.{key}: the number has the form FO-<number>')
        found += [f'fence_objections.{key}: {name} is empty' for name in OBJECTION_FIELDS if not row.get(name)]
        found += [f'fence_objections.{key}: unknown task {name}' for name in row.get('tasks') or [] if name not in data['tasks']]
        path = row.get('compliant_path') or {}
        if not isinstance(path.get('available'), bool) or not path.get('plan'):
            found.append(f'fence_objections.{key}: compliant_path needs available and plan')
        if row.get('status') not in ('OPEN', 'APPROVED', 'REJECTED', 'WITHDRAWN'):
            found.append(f"fence_objections.{key}: status {row.get('status')} is not defined")
        if row.get('status') == 'OPEN':
            if open_rules.setdefault(row.get('rule'), key) != key:
                found.append(f"fence_objections.{key}: same rule as {open_rules[row.get('rule')]}, add the evidence there")
        approval = row.get('approval') or {}
        if row.get('status') in ('APPROVED', 'REJECTED') and not all(
                approval.get(name) for name in ('approver_role', 'source', 'decided_on', 'scope')):
            found.append(f'fence_objections.{key}: a decision needs approver_role, source, decided_on and scope')
        source = str(approval.get('source') or '')
        if row.get('status') in ('APPROVED', 'REJECTED') and not re.search(r'https://\S', source) and not any(
                root.joinpath(name).is_file() for name in re.findall(r'[\w./-]+\.\w+', source) for root in (COMPONENT.parent, COMPONENT)):
            found.append(f'fence_objections.{key}: the source of the decision cannot be opened')
        if row.get('status') == 'APPROVED':
            wrong = [name for name in approval.get('paths') or [''] if not governance.fence_path(data, name)]
            found += [f'fence_objections.{key}: approval.paths needs exact files of the architecture or development rules, not '
                      f'{name!r}' for name in wrong]
        if row.get('status') == 'APPROVED' and governance.MACHINE_APPROVER.search(
                governance.canonical_text(approval.get('approver_role') or '')):
            found.append(f'fence_objections.{key}: only the architecture owner can approve')
    return found


def render_objection(key, row):
    """Renders one objection in the form that the architecture owner receives."""
    path = row['compliant_path']
    title = '待架构负责人确认' if row['status'] == 'OPEN' else row['status']
    return '\n'.join([
        f'【架构围栏异议｜{title}】{key}', f"任务、规则与出处：{'、'.join(row['tasks'])}；{row['rule']}；{row['source']}",
        f"冲突场景、复现依据和业务影响：{row['scenario']}；{row['impact']}",
        f"现行规则内可行方案及代价：{path['plan'] if path['available'] else '无合规方案。' + path['plan']}；{path.get('cost') or '无'}",
        f"建议调整的具体条款、理由与备选方案：{row['proposal']}；备选：{row['alternatives']}",
        f"影响的模块和任务、风险、验证与回退：{row['scope_and_risk']}", f"确认前继续做什么，暂停哪一部分：{row['meanwhile']}",
        f"需要架构负责人确认的具体选择：{row['question']}"])


def wired(component, headers):
    """Returns the production files outside the component that include one of its headers."""
    root, users = Path(component) / 'services' / 'multisim', []
    names = {name.removeprefix(rules.SIM) for name in headers if name.endswith('.h') and rules.is_production(name)}
    for source in sorted(root.rglob('*')) if names else []:
        name = source.relative_to(root).as_posix()
        if source.suffix in rules.SOURCE_SUFFIXES and not name.startswith('test/'):
            used = set(re.findall(r'#include "([^"]+)"', source.read_text(encoding='utf-8', errors='replace')))
            if any(header in used and header.rpartition('/')[0] != name.rpartition('/')[0] for header in names):
                users.append(rules.SIM + name)
    return users


def component_headers(task, registered, files=()):
    """Lists the headers inside the scope of a card: listed, changed, or registered next to a listed or changed source."""
    names = [*task.get('target_existing_files', []), *files]
    beside = [name.removesuffix('.cpp') + '.h' for name in names if name.endswith('.cpp')]
    return [name for name in dict.fromkeys([*names, *(name for name in beside if name in registered)])
            if name.endswith('.h') and any(rules.covers(path, name) for path in task.get('permitted_scope', []))]


def completion(task_id, data):
    """Keeps the five answers apart that a single word such as done would mix."""
    task, group = data['tasks'][task_id], classify(task_id, data)[0]
    state = task.get('_delivery') or {}
    headers = component_headers(task, data.get('target_reverse', {}))
    # deliver.py runs from a copy of the trusted base and says where the state in question is checked out.
    source = data.get('_source') or {'repo': governance.REPO, 'head': 'HEAD', 'tree': COMPONENT}
    users = wired(source['tree'], headers)
    host = ('VERIFIED' if reviewed(task) else 'RECORDED_BEFORE_RECEIPTS' if group in ('host', 'accepted') else
            'PARTIAL' if state.get('scope') == 'PARTIAL' or (task.get('stage_status') or {}).get('T3') else 'NOT_DONE')
    recheck = 'UNKNOWN：没有绑定提交的审核回执'
    if state:
        paths = [f'telephony_core_service/{path}' for path in task.get('permitted_scope', [])]
        code = governance.git('-C', str(source['repo']), 'diff', '--quiet', state['candidate'], source['head'], '--', *paths).returncode
        recheck = {0: 'NO', 1: f"YES：允许范围内的文件在 {state['candidate'][:12]} 之后有改动"}.get(code, 'UNKNOWN：找不到被审提交')
    return {'stages': {stage: LABELS[value[0]] for stage, value in admission(task_id, data).items()},
            'host_component': host,
            'production_wiring': 'WIRED：' + '、'.join(users[:3]) if users else 'NOT_WIRED' if headers else 'UNKNOWN：未登记头文件',
            'product_acceptance': 'ACCEPTED' if task['status'] == 'ACCEPTED' else 'NOT_RUN', 'needs_reverification': recheck}


def start_stage(task_id, data):
    """Returns the stage a developer would take next on a card, or None when nothing is open."""
    accepted = (data['tasks'][task_id].get('_delivery') or {}).get('stages', [])
    states, done = admission(task_id, data), {**dict.fromkeys(accepted, 'ACCEPTED'), **(data['tasks'][task_id].get('stage_status') or {})}
    if classify(task_id, data)[0] in ('product', 'accepted') or 'T4' in accepted:
        return None
    if states['T4'][0] == 'REVIEW_READY':
        return 'T4'
    if states['T3'][0] in ('OPEN', 'OPEN_PARTIAL'):
        return 'T3' if done.get('T2') else 'T2' if done.get('T1') else 'T1'
    if states['T3'][0] == 'AFTER_T2' or states['T2'][0] in ('OPEN', 'LEGACY_ONLY'):
        return 'T2' if done.get('T1') else 'T1'
    return 'T1' if states['T1'][0] == 'OPEN' else None


def same_files(left, right):
    return sorted({one for one in left for two in right if overlaps(one, two)})


def next_view(data, claims):
    """Lists what can be claimed, who works on what and a batch of cards that do not touch each other's files."""
    rows = []
    for name, task in data['tasks'].items():
        stage = start_stage(name, data)
        if stage is None:
            continue
        states = admission(name, data)
        taken = {other: same_files(task['permitted_scope'], claim['files']) for other, claim in claims.items() if other != name}
        rows.append({'task': name, 'title': task['title'], 'owner': task['owner'], 'group': classify(name, data)[0], 'stage': stage,
                     'stages': {key: value[0] for key, value in states.items()},
                     'waits_for': states['T3'][1] if states['T3'][0] in ('BLOCKED', 'AFTER_T2') else [],
                     'evidence_debt': evidence_debt(name, data), 'files': task['permitted_scope'],
                     'shared_files': [row['files'] for row in shared_rows(task, data['shared_file_ownership'])[0]],
                     'claimed_by': (claims.get(name) or {}).get('holder'),
                     'conflicts': {other: files for other, files in taken.items() if files}})
    # Cards whose production work can start come first, then evidence work, then early stages of blocked cards.
    order = {'T3': 0, 'T4': 1, 'T2': 2, 'T1': 3}
    rows.sort(key=lambda row: (row['group'] == 'blocked', order[row['stage']]))
    batch, reserved = [], []
    for row in rows:
        if row['group'] != 'blocked' and not row['claimed_by'] and not row['conflicts'] and not same_files(row['files'], reserved):
            batch.append(row['task'])
            reserved += row['files']
    return {'format': 'task_next/1', 'claimable': [row for row in rows if not row['claimed_by']],
            'claimed': [{'task': name, **{key: claim[key] for key in ('stage', 'holder', 'expires_at', 'files')}}
                        for name, claim in claims.items()],
            'parallel_batch': batch,
            'open_objections': [key for key, row in (data.get('fence_objections') or {}).items() if row['status'] == 'OPEN']}


def render_next(view):
    """Renders the claimable cards as text."""
    lines = ['可并行领取的下一批：' + ('、'.join(view['parallel_batch']) or '无'), '']
    for row in view['claimable']:
        if row['group'] == 'blocked':
            continue
        lines.append(f"{row['task']} {row['title']}（{row['owner']}）从 {row['stage']} 开始："
                     f"deliver.py claim {row['task']} --stage {row['stage']}")
        lines += [f"  还差 {text}" for text in [*row['waits_for'][:3], *row['evidence_debt']]]
        lines += [f"  与 {name} 正在修改的文件冲突：{'、'.join(files)}" for name, files in row['conflicts'].items()]
    early = [row['task'] for row in view['claimable'] if row['group'] == 'blocked']
    lines += ['', '前置未满足，但可以先做 T1 或 Legacy 刻画：' + ('、'.join(early) or '无')]
    lines += ['正在进行：' + ('；'.join(f"{row['task']} {row['stage']} {row['holder']} 到 {row['expires_at']}" for row in view['claimed']) or '无')]
    if view['open_objections']:
        lines.append('待架构负责人确认的围栏异议：' + '、'.join(view['open_objections']) + '（task_board.py --objections）')
    return '\n'.join(lines)


def change_view(before, after, key, files, claims):
    """Compares two states of the ledger: what a delivery opened, what still waits and what must be verified again."""
    opened, waiting = [], []
    for name in after['tasks']:
        old, new = classify(name, before), classify(name, after)
        lost = sorted(set(old[1]) - set(new[1]))
        if lost and not new[1]:
            opened.append({'task': name, 'reason': f"前置 {'、'.join(lost)} 已具备所需能力", 'stage': start_stage(name, after)})
        elif new[1] and key in after['tasks'][name]['depends_on']:
            waiting.append({'task': name, 'until': [f'{dep} 达到 Host 组件可用' for dep in new[1]]})
    code = [path for path in files if rules.is_production(path)]
    # A shared file reaches cards that only read it; when in doubt a card is listed rather than left out.
    again = [name for name, task in after['tasks'].items() if name != key and task['status'] != 'PRODUCT_GATED'
             and (reviewed(task) or task['status'] in (HOST_DONE, 'ACCEPTED') or (task.get('stage_status') or {}).get('T3'))
             and same_files([*task.get('permitted_scope', []), *task.get('target_existing_files', [])], code)]
    return {'format': 'task_change/1', 'task': key, 'completion': completion(key, after) if key in after['tasks'] else None,
            'remaining': (after['tasks'].get(key, {}).get('_delivery') or {}).get('remaining', []),
            'unlocked': opened, 'still_blocked': waiting, 'reverify': again, 'next': next_view(after, claims)}


def render_change(before, after, key, files, claims):
    """Renders the handover to the next developer."""
    view = change_view(before, after, key, files, claims)
    lines = []
    if view['completion']:
        names = {'host_component': 'Host 组件', 'production_wiring': '生产接入', 'product_acceptance': '产品验收', 'needs_reverification': '需重验'}
        lines.append(f'{key} 完成范围：' + '；'.join(f"{title} {view['completion'][name]}" for name, title in names.items()))
        lines += [f"  未完成（{row['kind']}）：{row['item']}，由 {row.get('task') or '待登记'} 承接" for row in view['remaining']]
    lines.append('刚解锁：' + ('；'.join(f"{row['task']}（{row['reason']}，从 {row['stage']} 开始）" for row in view['unlocked']) or '无'))
    lines.append('仍受阻：' + ('；'.join(f"{row['task']} 等 {'、'.join(row['until'])}" for row in view['still_blocked']) or '无'))
    lines.append('受影响、需重新验证：' + ('、'.join(view['reverify']) or '无'))
    lines.append('下一批可并行领取：' + ('、'.join(view['next']['parallel_batch']) or '无'))
    lines.append('这些任务之间没有独占文件冲突；共享登记可以并行，后推送者合并后重新检查。用 deliver.py next 查看详情。')
    return '\n'.join(lines)


def statistics(data):
    """Counts each dimension of the ledger separately."""
    tasks = data['tasks']
    states = {key: admission(key, data) for key in tasks}
    return {
        'groups': {key: sum(classify(name, data)[0] == key for name in tasks) for key, _, _ in GROUPS},
        't3': Counter(state['T3'][0] for state in states.values()),
        'stages': {stage: Counter((task.get('stage_status') or {}).get(stage, '') for task in tasks.values())
                   for stage in STAGES},
        'facts': Counter(fact['status'] for fact in data['behavior_facts'].values()),
        'without_target_case': sum(fact['target_inventory_status'] == 'NO_VERIFIED_TARGET_CASE'
                                   for fact in data['behavior_facts'].values()),
        'decisions': Counter(entry['handling'] for entry in data['decision_register']['items'].values()),
        'assignments': Counter(row['assignment_state'] for row in data['shared_file_ownership']),
    }


def link(task_id):
    """Links a task to its card in the development guide."""
    return f"[{task_id}](SIM_Development_Guide.md#{task_id.lower().replace('.', '')})"


def missing_summary(task_id, data):
    """Summarizes in one cell what still separates the task from T3."""
    group, waiting = classify(task_id, data)
    if group == 'host':
        return '；'.join(admission(task_id, data)['T3'][1]) or '—'
    items = [entry for _, entry in task_items(task_id, data) if entry['blocks'] == 'T3']
    own = sum(entry['kind'] != 'external' for entry in items)
    decisions = [key for key, entry in task_decisions(task_id, data) if entry['handling'] == 'DECISION_REQUIRED'
                 and not entry.get('resolution') and not governance.delegated(data, key)]
    parts = [f"前置 {'、'.join(waiting)}"] if waiting else []
    parts += [f'本卡刻画 {own} 项'] if own else []
    parts += [f'外部输入 {len(items) - own} 项'] if len(items) > own else []
    if task_id == 'P2.1-T01' and governance.reviewed_card_slice(data['tasks'][task_id]):
        parts.append('LD-03 个性化锁不在旧组件验收内，需单独取证')
    parts += [f"分支裁决 {'、'.join(decisions)}"] if decisions else []
    return '；'.join(parts) or '—'


def shared_cell(task, ownership):
    """Names the maintainer roles of shared files, marking those the task only reads."""
    editable, reads = shared_rows(task, ownership)
    names = list(dict.fromkeys(row['maintainer_role'] for row in editable))
    names += [f'{role}（只读）' for role in dict.fromkeys(row['maintainer_role'] for row in reads) if role not in names]
    return '、'.join(names) or '—'


def render_statistics(data):
    """Renders the separate counts with their meaning."""
    counts = statistics(data)
    total = len(data['tasks'])
    titles = {key: title for key, title, _ in GROUPS}
    lines = ['<a id="statistics"></a>', '', '## 分类统计', '',
             '每张表是一个独立维度，不同表的数字不能相加，也不能合成完成率。', '',
             f'**任务分组。** 每张任务只属于一组，合计 {total} 张。', '', '| 分组 | 任务数 |', '| --- | ---: |']
    lines += [f'| {titles[key]} | {counts["groups"][key]} |' for key in titles]
    lines += ['', '**T3 准入。** 同一批任务按能否修改 Target 生产代码再分一次，合计相同。', '',
              '| T3 状态 | 任务数 |', '| --- | ---: |']
    lines += [f'| {label} | {counts["t3"][key]} |' for key, label in LABELS.items() if counts['t3'][key]]
    lines += ['', '**阶段记录。** 各阶段分别统计台账登记值，同一任务会出现在多个阶段。有记录不等于该阶段完成。', '',
              '| 阶段 | 有登记的任务 | 登记值 |', '| --- | ---: | --- |']
    for stage in STAGES:
        rows = {key: number for key, number in counts['stages'][stage].items() if key}
        text = '、'.join(f'`{key}` {number}' for key, number in sorted(rows.items(), key=lambda row: (-row[1], row[0])))
        lines.append(f'| {stage} | {sum(rows.values())} | {text or "—"} |')
    definitions = data['legacy_evidence_review']['status_definitions']
    lines += ['', f'**Legacy 证据。** {len(data["behavior_facts"])} 条行为事实，每条只有一个状态。', '',
              '| 状态 | 条数 | 含义 |', '| --- | ---: | --- |']
    lines += [f'| `{key}` | {counts["facts"][key]} | {text} |' for key, text in definitions.items()]
    lines += ['', f'其中 {counts["without_target_case"]} 条还没有经过核对的 Target 业务用例。'
              '这是行为事实的数量，与任务数口径不同：一张任务可以对应多条事实，一条事实也可以由多张任务承接。', '',
              '**待裁决与旧行为登记。**', '', '| 处理方式 | 条数 | 含义 |', '| --- | ---: | --- |']
    lines += [f'| `{key}` | {counts["decisions"][key]} | {text} |'
              for key, text in data['decision_register']['handling_definitions'].items()]
    lines += ['', '**共享文件责任。**', '', '| 状态 | 登记项 | 含义 |', '| --- | ---: | --- |']
    lines += [f'| `{key}` | {counts["assignments"][key]} | {text} |'
              for key, text in data['shared_file_governance']['assignment_states'].items()]
    return lines + [''] + render_domains(data)


def render_domains(data):
    """Renders the group counts of every business domain."""
    tasks = data['tasks']
    lines = ['**业务领域。** 每张任务按领域计一次。', '',
             '| 领域 | 任务数 | 可以领取 | 前置未满足 | Host 已实现 | 产品门禁 | 已验收 | 有阶段记录 |',
             '| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |']
    for anchor, domain in data['development_guide']['domains'].items():
        rows = [name for name, task in tasks.items() if task['package'] in domain['packages']]
        groups = Counter(classify(name, data)[0] for name in rows)
        numbers = [len(rows)] + [groups[key] for key, _, _ in GROUPS] + [sum(bool(tasks[t].get('stage_status')) for t in rows)]
        lines.append(f"| [{domain['name']}](SIM_Development_Guide.md#{anchor}) | "
                     f"{' | '.join(str(number) for number in numbers)} |")
    return lines + ['']


def render_groups(data):
    """Renders one table per task group and the missing items of claimable tasks."""
    tasks, ownership = data['tasks'], data['shared_file_ownership']
    lines = []
    for key, title, meaning in GROUPS:
        members = [name for name, task in tasks.items() if classify(name, data)[0] == key]
        if not members:
            continue
        lines += [f'<a id="group-{key}"></a>', '', f'## {title}（{len(members)}）', '', meaning, '',
                  '| 任务 | 标题 | Owner | T1 | T2 | T3 | T3 还缺什么 | 共享文件维护角色 |',
                  '| --- | --- | --- | --- | --- | --- | --- | --- |']
        for name in members:
            states = admission(name, data)
            cells = ' | '.join(LABELS[states[stage][0]] for stage in STAGES[:3])
            lines.append(f"| {link(name)} | {tasks[name]['title']} | {tasks[name]['owner']} | {cells} | "
                         f"{missing_summary(name, data)} | {shared_cell(tasks[name], ownership)} |")
        lines.append('')
        if key == 'ready':
            lines += ['### 可领取任务离 T3 还差什么', '']
            for name in members:
                state, reasons = admission(name, data)['T3']
                lines += [f'**{link(name)} {tasks[name]["title"]}**：{LABELS[state]}', '']
                lines += [f'- {reason}' for reason in reasons] + ['']
    return lines


def render_decisions(data):
    """Renders the register entries a person has to decide."""
    counts = Counter(governance.route(data, key).get('mode', '未分流')
                     for key, row in governance.pending_items(data) if row['handling'] == 'DECISION_REQUIRED')
    remaining = sum(count for mode, count in counts.items() if mode not in ('L1', 'L2', 'ENGINEERING'))
    lines = ['<a id="decisions"></a>', '', '## 待裁决事项', '',
             f'**仍需人工判断 {remaining} 项**。产品联验与任务验收另行取证。', '',
             '按当前台账分流，' + '，'.join(f'{mode} {count} 项' for mode, count in sorted(counts.items())) + '。'
             '修改权限仍需用 --task 核实可信基线。', '']
    if remaining:
        lines += ['下表只列仍须人工判断的部分。先看[自主范围与风险记录](SIM_AI_Decision_and_Risk_Record.md)，SPLIT 只暂停保留事项。原分类统计包含已分流事项。', '',
             '| 编号 | 事项 | 需要决定什么 | 建议 | 裁决角色 | 影响范围 |', '| --- | --- | --- | --- | --- | --- |']
        lines += [f"| {key} | {entry['title']} | {entry['question']} | {entry['recommendation']} | "
              f"{entry['decider_role']} | {entry['blocks']} |"
              for key, entry in data['decision_register']['items'].items() if entry['handling'] == 'DECISION_REQUIRED'
                 and not entry.get('resolution') and not governance.delegated(data, key)]
    if any(governance.decision_state(row) == 'APPROVED' for row in data['decision_register']['items'].values()):
        lines += ['### 已登记的人工裁决', '', '使用前以 `--decision` 核实可信基线。', '']
    for key, row in data['decision_register']['items'].items():
        resolution = governance.resolution_of(row) or {}
        if resolution.get('outcome') == 'APPROVED':
            record = resolution['approval']['record'].removeprefix('docs/')
            lines.append(f"- [{key}]({record}) {'、'.join(row['tasks'])} · {resolution['decision']}。")
    return lines + ['']


def render_shared(data):
    """Renders the responsibility matrix of shared files."""
    governance = data['shared_file_governance']
    lines = ['<a id="shared-files"></a>', '', '## 共享文件责任', '', governance['policy'], '',
             governance['pending'], '',
             '| 路径 | 业务 Owner | 谁可以改 | 检查角度 | 接口边界 | 测试与门禁 | 并发冲突 |',
             '| --- | --- | --- | --- | --- | --- | --- |']
    for row in data['shared_file_ownership']:
        lines.append(f"| {'<br>'.join(f'`{path}`' for path in row['paths'])} | {row['business_owner']} | "
                     f"{row['editors']} | {row['maintainer_role']}、{row['reviewer_role']} | {row['approval']} | "
                     f"{row['gate']} | {row['conflict']} |")
    return lines + ['']


def render(data):
    """Renders the Markdown view for the task JSON content."""
    rules = data['development_guide']['admission_rules']
    lines = [
        '# SIM 任务准入和可领取任务', '',
        '<!-- Generated by services/multisim/test/scripts/task_board.py; do not edit. -->', '',
        f"由[任务 JSON](SIM_Migration_Tasks.json)（更新于 {data['date']}）生成，test.py integrity 检查是否一致。"
        '第一次领取先看[领取步骤](SIM_Developer_Task_Onboarding_Guide.md#claim)。', '',
        '在 `telephony_core_service/` 下查看准入摘要或生成提示词。去掉 `--brief` 查看完整卡片。', '',
        '```bash', 'python3 -B services/multisim/test/scripts/task_board.py --task P2.4-T01 --brief',
        'python3 -B services/multisim/test/scripts/task_board.py --task P2.4-T01 --prompt', '```', '',
        '[可以领取](#group-ready) · [前置未满足](#group-blocked) · [Host 已实现](#group-host) · '
        '[产品门禁](#group-product) · [待裁决事项](#decisions) · [共享文件责任](#shared-files) · [分类统计](#statistics)', '',
        '<a id="stages"></a>', '', '## 四个阶段的准入条件', '',
        '| 阶段 | 什么时候可以开始 | 可以做什么 | 交付条件 |', '| --- | --- | --- | --- |']
    lines += [f"| {stage} {rule['name']} | {rule['enter']} | {rule['allows']} | {rule['exit']} |"
              for stage, rule in rules['stages'].items()]
    lines += ['', rules['legacy_tests'], '', rules['registration'], '']
    lines += [f'- {text}。' for text in rules['not_equivalent']]
    lines += [f'- 前置“已满足”指前置任务和它的全部上游都是 `{HOST_DONE}` 或 `ACCEPTED` 且没有 `host_remaining`，或由独立审核接受为 COMPONENT、HOST 且没有剩余项在 `blocks` 中写明本任务。LD-27 仅对指定直接下游复用 Card 组件，保留其他前置和整卡责任。', '']
    contract = data.get('activation_evolution_contract')
    if contract:
        bound = '、'.join(name for name, task in data['tasks'].items() if task.get('multi_card_contract'))
        lines += [f"多卡演进契约（`{contract['milestone']}`）：{contract['design']}。"
                  f"{bound} 须遵守任务卡 `multi_card_contract` 中的容量准入、Port 路由和角色候选约束。", '']
    lines += render_groups(data) + render_decisions(data) + render_shared(data) + render_statistics(data)
    return '\n'.join(lines)


def brief(task_id, data):
    """A bounded index for starting work. Reuse the same stage and authority derivation as the full card."""
    task = data['tasks'][task_id]
    states = admission(task_id, data)
    stage = ' · '.join(f'{key} {LABELS[value[0]]}' for key, value in states.items())
    policy = governance.delegation(data)
    lines = [f"{task_id} {task['title']}  |  {task['owner']}  |  {task['status']}", stage,
             f"缺口  {missing_summary(task_id, data)}",
             f"验收  {task.get('acceptance_assertions')}", f"产品边界  {task.get('product_gate')}"]
    extra = task.get('admission') or {}
    for name in ('t3_open_scope', 't3_done_scope', 'host_remaining'):
        if extra.get(name):
            lines.append(f"{name}  {extra[name]}")
    if uses_card_review(task_id, data):
        lines.append('LD-27 只复用已复审的 Host 组件，其他前置、公开查询与产品证据仍需核实。')
    if task.get('task_kind') == 'BUSINESS_MIGRATION' and governance.delegated(data, 'LD-28'):
        lines.append('LD-28 仅限合法领取的 T2 在四个文件追加独立用例。登记 legacy_test_claims，由独立审核核对。')
    if not policy:
        lines.append('无可信预授权。不得自行选择待决结果，先核对 --check-changes。')
    for key, item in task_decisions(task_id, data):
        rule = governance.route(data, key)
        if rule:
            label = {'SPLIT': '仅做隔离和取证', 'L3': '仅取证，争议需人工决定',
                     'ENGINEERING': '工程规则'}.get(rule['mode'], '限定自主')
            lines.append(f"{key} {rule['mode']} {label}  {rule['scope']}。核对 {rule['counterexample']}。")
        else:
            lines.append(f"{key} {governance.decision_state(item)}  {item['title']}。查 --decision {key} 核实生效范围。")
    scope = task.get('permitted_scope', [])
    lines.append('允许范围（部件相对路径，受阶段限制）')
    lines.extend('  ' + path for path in scope)
    edits, _ = shared_rows(task, data['shared_file_ownership'])
    if edits:
        lines.append('共享文件审核角度  ' + '、'.join(dict.fromkeys(row['reviewer_role'] for row in edits)))
    plan = task.get('compatibility_testing') or {}
    lines.append('行为登记  ' + ('、'.join(plan.get('required_behaviors', [])) or '无完整行为清单，不能声明兼容'))
    lines.append('正式契约索引  ' + '、'.join(
        key for key, row in data['decision_register'].get('formal_decisions', {}).items()
        if {'ALL', task_id}.intersection(row.get('scope_tasks', []))))
    lines.append(f"剩余与进度  {next_step(task_id, data)}")
    lines += [f'其他任务移交  {text}' for text in handed_over(task_id, data)]
    lines.append('规则出处  ' + '；'.join(f"{row['rule']} {row['source'].removeprefix(rules.PREFIX)}"
                                        for row in rules.rule_sources(task_id, data)[:5]))
    lines += [f'下一步  --task {task_id} --focus contract（约束）/ source（入口）/ facts（事实）/ tests（测试）/ deps（前置）',
              '修改前逐项核对相关契约、共享权限及原始证据。未决部分保持隔离。Host 不证明产品验收。']
    return '\n'.join(lines)


def next_step(task_id, data):
    """Says in one line which stage comes next and which command starts it."""
    stage = start_stage(task_id, data)
    state = data['tasks'][task_id].get('_delivery') or {}
    if stage is None:
        rest = (data['tasks'][task_id].get('admission') or {}).get('host_remaining')
        if rest:
            return f'剩余 Host 工作：{rest}。条件具备后运行 deliver.py claim {task_id} --stage T3'
        return f"没有可领取的阶段。{state.get('next_action') or '见产品边界'}"
    waits = admission(task_id, data)['T3'][1] if admission(task_id, data)['T3'][0] in ('BLOCKED', 'AFTER_T2') else []
    debt = '。声明 T3 或 T4 前先登记逐行为的双端证据' if evidence_debt(task_id, data) else ''
    return f'从 {stage} 开始：deliver.py claim {task_id} --stage {stage}' + (f"。T3 还差 {len(waits)} 项" if waits else '') + debt


def handed_over(task_id, data):
    """Lists what the reviewed deliveries of other cards left to this card."""
    return [f"{row['item']}（来自 {key}）" for key, task in data['tasks'].items() if key != task_id
            for row in (task.get('_delivery') or {}).get('remaining', []) if row.get('task') == task_id]


def evidence_debt(task_id, data):
    """Names the evidence rows that a card from before the evidence register still owes (behavior_evidence.py checks it)."""
    plan = data['legacy_evidence_review'].get('compatibility_evidence_migration') or {}
    return ['没有逐行为的双端证据。登记前不改 status 和 stage_status，T1、T2 由审核回执推导。'
            '声明 T3、T4 前在 behavior_facts 登记 compatibility_evidence，并把本任务移出 pending_tasks（测试工程指导 5.8）'
            ] if task_id in plan.get('pending_tasks', []) else []


def material(task_id, data):
    """Collects for one card what a design needs. Every rule is cited with its source instead of being copied."""
    task = data['tasks'][task_id]
    plan = task.get('compatibility_testing') or {}
    contract, source, tests, deps = (json.loads(focus(task_id, data, topic)) for topic in ('contract', 'source', 'tests', 'deps'))
    return {'format': 'task_material/1', 'task': task_id, 'title': task['title'], 'owner': task['owner'],
            'next_stage': start_stage(task_id, data), 'next': next_step(task_id, data), 'stages': deps['stages'],
            'predecessors': deps['predecessors'], 'completion': completion(task_id, data),
            'permitted_scope': task.get('permitted_scope', []), 'forbidden': task.get('forbidden'),
            'shared_edits': contract['shared_edits'], 'shared_reads': contract['shared_reads'],
            'writer_units': task.get('writer_units'), 'multi_card_contract': task.get('multi_card_contract'),
            'rules': rules.rule_sources(task_id, data), 'mechanism': task.get('mechanism'),
            'legacy': {name: source.get(name) for name in ('legacy_source', 'legacy_entry', 'facts')},
            'target': {name: source.get(name) for name in ('target_directory', 'target_existing_files')},
            'counterexamples': plan.get('counterexamples', []), 'acceptance': task.get('acceptance_assertions'),
            'execution_audit': tests.get('execution_audit'), 'commands': {**(task.get('commands') or {}), **tests['delivery']},
            'evidence_gaps': [*evidence_debt(task_id, data), *plan.get('missing_evidence', []), *[entry['item'] for _, entry in task_items(task_id, data)]],
            'handed_over': handed_over(task_id, data),
            'open_objections': {key: row for key, row in (data.get('fence_objections') or {}).items()
                                if row['status'] == 'OPEN' and task_id in row['tasks']}}


@functools.lru_cache(maxsize=None)
def audited_methods():
    """Lists, per defining file, the Target methods whose execution the full regression requires."""
    required = sorted({(owner, method) for name in execution_audit.TARGET_SLICES
                       for owner, methods in execution_audit.required_methods(name).items() for method in methods})
    root = COMPONENT / 'services' / 'multisim'
    rows = []
    for path in sorted(root.rglob('*')):
        if path.suffix not in ('.cpp', '.h') or path.relative_to(root).parts[0] == 'test':
            continue
        text, header = path.read_text(encoding='utf-8'), path.suffix == '.h'
        methods = [f'{owner}::{method}' for owner, method in required
                   if owner in text and defines(text, owner, method, header)]
        if methods:
            rows.append({'file': path.relative_to(COMPONENT).as_posix(), 'header_inline': header, 'methods': methods})
    return rows


def defines(text, owner, method, header):
    """Returns whether a file defines a method, out of line or inside the class body of a header."""
    if re.search(rf'^(?=\S)[^\n;=]*\b{owner}::{method}\s*\(', text, re.M):
        return True
    bodies = re.findall(rf'^(?:class|struct) {owner}\b[^;{{]*\{{.*?^\}};', text, re.M | re.S) if header else []
    return any(re.search(rf'\b{method}\s*\([^;{{}}]*\)[^;{{}}]*\{{', body) for body in bodies)


def focus(task_id, data, topic, fact_id=None):
    """Read only the requested task fields. Plans stay separate from runnable commands."""
    t = data['tasks'][task_id]
    if topic == 'facts':
        ids = [fact_id] if fact_id else t['sim_ids']
        facts = data['behavior_facts']
        if fact_id and fact_id not in t['sim_ids']:
            raise ValueError(f'{task_id} does not reference {fact_id}')
        # Broad product-gate tasks can aggregate the entire component. List the facts before expanding one.
        view = {key: {name: facts[key].get(name) for name in ('label', 'status')} for key in ids}
        if fact_id or len(ids) <= 8:
            for key in ids:
                row = facts[key]
                view[key]['confirmed_behavior'] = row.get('confirmed_behavior')
                view[key]['open_items'] = [e for e in row.get('open_items', []) if task_id in e['tasks']]
                view[key]['evidence'] = [{k: e.get(k) for k in ('behavior_id', 'scenario_id', 'evidence_status')}
                                         for e in row.get('compatibility_evidence', []) if e['task_id'] == task_id]
        else:
            view['expand'] = 'index only: --focus facts --fact SIM-xxx'
        return json.dumps(view, ensure_ascii=False, indent=2)
    fields = {
        'contract': ('behavior_contracts', 'acceptance_assertions', 'forbidden', 'admission',
                     'permitted_scope', 'shared_interface', 'shared_assertion_refs', 'writer_units',
                     'multi_card_contract', 'product_gate'),
        'source': ('legacy_source', 'legacy_entry', 'target_directory', 'target_existing_files', 'mechanism'),
        'tests': ('existing_tests', 'existing_both', 'commands', 'compatibility_testing', 'test_status'),
        'deps': ('depends_on', 'stage_status', 'claim_notes'),
    }
    view = {'task': task_id, **{k: t[k] for k in fields[topic] if k in t}}
    if topic == 'contract':
        view['shared_edits'], view['shared_reads'] = shared_rows(t, data['shared_file_ownership'])
        if t['status'] != 'PRODUCT_GATED':
            view['registration'] = data['development_guide']['admission_rules']['registration']
        view['rules'] = [key for key, _ in task_decisions(task_id, data)]
        view['report_checks'] = {k: governance.evidence_tags(data, k) for k in view['rules']
                                 if governance.evidence_tags(data, k)}
    if topic == 'source':
        view['facts'] = {key: data['behavior_facts'][key]['label'] for key in t['sim_ids']}
    if topic == 'deps':
        view['stages'] = admission(task_id, data)
        view['predecessors'] = {dep: {'status': data['tasks'][dep]['status'],
                                      'host_complete': satisfied(dep, data['tasks'], consumer=task_id),
                                      'component_only': dep == 'P2.1-T01' and uses_card_review(task_id, data)}
                                for dep in t['depends_on']}
        view['open'] = [dict(fact=key, **entry) for key, entry in task_items(task_id, data)]
    if topic == 'tests':
        view['cwd'] = 'repository root'
        view['delivery'] = {
            'when': '改动生产代码、测试、构建或测试脚本后，交付前运行受影响后端的全量回归。共用代码两端都跑。不加 --sanitizer 或 --filter',
            'target': 'python3 -B "$TEST/scripts/test.py" all --backend target',
            'legacy': 'python3 -B "$TEST/scripts/test.py" all --backend legacy',
            'pass': '以命令退出码 0 为准。用例全部通过但执行审计失败，仍是不通过'}
        view['execution_audit'] = [row for row in audited_methods()
                                   if any(overlaps(row['file'], path) for path in t.get('permitted_scope', []))]
        if view['execution_audit']:
            view['execution_audit_rule'] = (
                '以上方法须由 Target 测试经真实生产入口执行，计数为 0 则全量回归失败。测试不要直接调用 header_inline '
                '为 true 的方法，否则链接后可能统计不到。不得为通过审计修改清单，清单有误时先给出反例，再单独修正清单并送独立审核')
        view['proposals_only'] = {k: t[k] for k in (
            'proposal_commands', 't2_proposals', 'suggested_target_case', 'suggested_test_file') if k in t}
    return json.dumps(view, ensure_ascii=False, indent=2)


def read_section(spec):
    """Read a named section only, with the next explicit anchor as its boundary."""
    filename, _, anchor = spec.partition('#')
    if not anchor or Path(filename).name != filename or not filename.endswith('.md'):
        raise ValueError('use a file name and explicit anchor in docs, e.g. MultiSIM_CPP_Coding_Standard.md#ai')
    path = TASKS.parent / filename
    if not path.is_file() or path.is_symlink():
        raise ValueError('unknown document')
    _, match, body = path.read_text(encoding='utf-8').partition(f'<a id="{anchor}"></a>')
    if not match:
        raise ValueError('unknown explicit anchor')
    return body.partition('<a id="')[0].strip()


def task_card(task_id, data):
    """Renders the admission, evidence and scope of one task as plain text."""
    task = data['tasks'][task_id]
    states = admission(task_id, data)
    editable, reads = shared_rows(task, data['shared_file_ownership'])
    scope = task.get('permitted_scope', [])
    lines = [f"{task_id} {task['title']}（{task['owner']}）",
             f"状态：{task['status']}。{data['development_guide']['status_definitions'][task['status']]}", '', '准入']
    names = data['development_guide']['admission_rules']['stages']
    for stage in STAGES:
        state, reasons = states[stage]
        lines.append(f"  {stage} {names[stage]['name']}：{LABELS[state]}")
        lines += [f'     - {reason}' for reason in reasons]
    if task.get('claim_notes') or task.get('stage_status'):
        lines += ['', '已有进展']
        lines += [f'  {stage}：{value}' for stage, value in (task.get('stage_status') or {}).items()]
        lines += [f"  {task['claim_notes']}"] if task.get('claim_notes') else []
    lines += ['', '允许修改'] + [f'  {path}' for path in scope]
    registration = data['development_guide']['admission_rules'].get('registration')
    if registration and task['status'] != 'PRODUCT_GATED':
        lines.append(f'  {registration}')
    references = [path for path in task.get('target_existing_files', []) if not any(overlaps(path, own) for own in scope)]
    if references:
        lines += ['只读参考，需要修改时登记给拥有该路径的任务'] + [f'  {path}' for path in references]
    for title, rows in (('允许范围内的共享文件，改动由独立审核逐项核对，角色名只表示检查角度', editable), ('只读的共享文件', reads)):
        if rows:
            lines += [title] + [f"  {'、'.join(row['paths'])}：检查角度 {row['maintainer_role']}、{row['reviewer_role']}。"
                                f"边界（越界时默认保持原样）{row['approval']}" for row in rows]
    sources = [f"  {row['path']}:{row['line']} {row['symbol']}" for row in task.get('legacy_source', [])]
    lines += ['', 'Legacy 源码'] + (sources or ['  未登记'])
    sim_ids = task.get('sim_ids', [])
    lines += ['', '行为事实（open_items 和源码位置见任务 JSON 的 behavior_facts）']
    if task['status'] == 'PRODUCT_GATED':
        lines.append(f"  {'、'.join(sim_ids) or '未登记'}")
    else:
        for key in sim_ids:
            fact = data['behavior_facts'][key]
            lines.append(f"  {key} {fact['label']}（{fact['status']}）：{fact.get('confirmed_behavior') or '未证实'}")
    notes = [f"  {key} {entry['title']}（{entry['handling']}）："
             + ('建议（未批准）：' if entry['handling'] in governance.PENDING else '处理：') + entry['recommendation']
             if entry.get('resolution') is None else f"  {key} {entry['title']}（{entry['resolution'].get('outcome')}）"
             + f" {entry['resolution'].get('decision', '')}，用 --decision {key} 核实生效范围。"
             for key, entry in task_decisions(task_id, data) if not governance.delegated(data, key)]
    if notes:
        lines += ['', '旧行为登记与裁决'] + notes
    lines += authority_lines(task_id, data)
    commands = task.get('commands') or {}
    lines += ['', '测试', f"  已有用例：{'、'.join(task.get('existing_tests') or []) or '无'}",
              f"  建议测试文件：{task.get('suggested_test_file') or '未指定'}"]
    lines += [f'  {name}：{commands[name]}' for name in ('setup', 'list') if commands.get(name)]
    lines += [f'  {name}：{text}' for name in ('legacy', 'target', 'both')
              for text in ([commands[name]] if isinstance(commands.get(name), str) and commands[name]
                           else commands.get(name) or [])]
    lines += compatibility_lines(task_id, data)
    lines += ['', f"验收：{task.get('acceptance_assertions')}", f"产品证据：{task.get('product_gate')}", '',
              f'统一 AI 开发提示词：task_board.py --task {task_id} --prompt（正文在 docs/SIM_Migration_Overview.md#ai-task-prompt）']
    return '\n'.join(lines)


def authority_lines(task_id, data):
    """Prints what the task may decide itself and which branches wait for a person."""
    rules = data['decision_register'].get('governance')
    if not rules:
        return []
    task = data['tasks'][task_id]
    levels = rules['authority_levels']
    lines = ['', '裁决与权限（说明见 docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md）',
             f"  可以自主：{levels['AI_TASK_BOUND']['scope']}条件：{levels['AI_TASK_BOUND']['condition']}",
             f"  独立审核后放行：{levels['MAINTAINER_REVIEW']['scope']}",
             f"  保留事项，默认保持原样并继续：{levels['HUMAN_DECISION']['scope']}"]
    formal = [f"{key} {row['title']}" for key, row in data['decision_register'].get('formal_decisions', {}).items()
              if row.get('status') == 'APPROVED' and (task_id in row.get('scope_tasks', []) or
                                                      'ALL' in row.get('scope_tasks', []))]
    lines += ['  适用的正式批准：' + ('；'.join(formal) if formal else '无')]
    excluded = (data['tasks'][task_id].get('admission') or {}).get('decision_exclusions') or {}
    lines += ['  L0 常规实现。L1 兼容选择有风险时留痕。L2 授权内取舍必须记录。L3 仅暂停争议分支。',
              '  在 ai_decisions 追加选择、风险、反例与撤销办法，运行 task_board.py 生成独立记录。']
    if uses_card_review(task_id, data):
        lines.append('  LD-27 仅复用已复审 Card 组件，不含个性化锁、公开查询、真实通知或产品。')
    if task.get('task_kind') == 'BUSINESS_MIGRATION' and governance.delegated(data, 'LD-28'):
        lines.append('  LD-28 T2 可凭 legacy_test_claims 追加独立测试，由独立审核核对。')
    for key, item in governance.pending_items(data, task_id):
        if item['handling'] == 'NEEDS_TEST':
            lines.append(f"  {key} 先补 T2 取证  {item['title']}，不得提前声明兼容。")
        rule = governance.route(data, key)
        if rule:
            lines += [f"  {rule['mode']} {key} 可做：{rule['scope']}。反例或保留项：{rule['counterexample']}"]
    waiting = [(key, entry) for key, entry in governance.pending_items(data, task_id)
               if entry['handling'] == 'DECISION_REQUIRED' and not governance.delegated(data, key)
               if entry.get('blocked_stages', governance.DEFAULT_STAGES)]
    for key, entry in waiting:
        spec = governance.route(data, key)
        remaining = spec['counterexample'] if spec.get('mode') == 'SPLIT' else entry['blocks']
        lines += [f"  暂停的分支：{key} {entry['title']}，阻塞 {remaining}，由{entry['decider_role']}裁决",
                  f'    查看：task_board.py --decision {key}']
        if key in excluded:
            lines.append(f'    已登记的排除：{excluded[key]}')
    if waiting:
        lines += ['  裁决前允许'] + [f'    {text}' for text in rules['allowed_while_pending']]
        lines += ['  裁决前禁止'] + [f'    {text}' for text in rules['forbidden_while_pending']]
    return lines


def compatibility_lines(task_id, data):
    """Prints the entries, effects, counterexamples and gaps of the compatibility tests of one task."""
    plan = data['tasks'][task_id].get('compatibility_testing')
    if not plan:
        return ['', '兼容测试', '  未登记。声明与 Legacy 一致前，先按测试工程指导 5.8 节登记行为和证据。']
    states = {'BOTH_PASS': '双端通过', 'TARGET_NOT_IMPLEMENTED': 'Target 未实现', 'DECISION_OPEN': '待裁决',
              'FAIL': '双端不一致', 'NOT_RUN': '未执行'}
    lines = ['', '兼容测试（写法见 docs/SIM_Test_Engineering_Developer_Guide.md#behavior-guardrail）']
    for fact in data['behavior_facts'].values():
        for row in fact.get('compatibility_evidence', []):
            if row['task_id'] == task_id:
                lines += [f"  {row['behavior_id']}：{states[row['evidence_status']]}，场景 {row['scenario_id']}",
                          f"    Legacy 入口：{row['legacy_entry']}",
                          f"    Target 入口：{row.get('target_entry') or '未实现'}",
                          f"    观测：{'、'.join(row['observable_effects'])}",
                          f"    范围：{row['coverage_boundary']}", f"    人工审查：{row['human_review']}"]
    lines += ['  已知反例'] + [f'    {text}' for text in plan['counterexamples']]
    commands = plan['commands']
    lines += ['  执行'] + [f'    {text}' for text in [*commands['both'], commands.get('replay'), commands['mutation'],
                                                  commands['admit']] if text]
    lines += ['  待补证据'] + [f'    {text}' for text in plan['missing_evidence']]
    return lines + [f"  完成条件：{plan['completion_rule']}"]


def render_risks(data):
    """Render an auditable history without treating proposed choices as approvals."""
    policy = governance.delegation(data)
    items = data['decision_register']['items']
    routes = policy.get('routes', {})
    lines = ['# MultiSIM AI 自主决策与风险记录', '',
             '由任务台账生成。先核对可信基线，再按适用范围工作。授权不证明已经实现、验证或获得人工批准。', '',
             '[填写规则与命令](SIM_Architecture_Decision_and_AI_Authority_Guide.md#delegation) · '
             '[任务准入](SIM_Claimable_Tasks.md) · [原始台账](SIM_Migration_Tasks.json)', '',
             '## 当前分流与容易误判的边界', '', f"规则版本 `{policy.get('version')}`。L1 保留已定义行为，L2 仅限列出的取舍。"
             'ENGINEERING 是工程权限。SPLIT 仅允许表中准备工作，L3 不授权选择争议行为。', '',
             '| 业务问题 | 处理 | 可以做什么 | 如何验证或何时升级 | 追溯 |', '| --- | --- | --- | --- | --- |']
    for key, spec in routes.items():
        row = items.get(key, {})
        mode = spec['mode'] if governance.route(data, key) else governance.decision_state(row)
        scope = (governance.resolution_of(row) or {}).get('decision') or spec['scope']
        lines.append(f"| {row.get('title')} | {mode} | {scope} | {spec['counterexample']} | "
                     f"{key} · {'、'.join(spec['tasks']) or '业务任务 T2'} |")
    lines += ['', '## 逐项验证', '',
              '用 `--decision LD-xx` 或单任务 `--focus contract` 查看报告标记。'
              '每个标记后写本任务的实测、用例与证据位置。检查器核对覆盖和报告来源，独立审核逐项核对实际语义。', '',
              '## 实际决策和修订历史', '']
    if not data.get('ai_decisions'):
        lines += ['目前没有登记业务选择。上表只定义决策边界。', '']
    for row in data.get('ai_decisions', []):
        lines += [f"### {row['context']} · {row['state']}", '',
                  f"选择了{row['choice']}。另一个选项是{row['alternative']}。", '',
                  f"- 依据为{row['basis']}", f"- 可能的误判为{row['risk']}",
                  f"- 反例与检验方法为{row['counterexample']}", f"- 撤销或纠正办法为{row['rollback']}",
                  f"- 验证依据为 `{row['evidence']}`，提交 `{row['commit'] or '未验证'}`",
                  f"- {row['task']} · {row['rule']} · 版本 {row['version']} · {row['date']} · {row['actor']} · "
                  f"记录 {row['id']} · 前一条 {row['previous'] or '无'}", '']
    return '\n'.join(lines)


def prompt(task_id):
    """Returns the authoritative prompt of the overview, request and working steps, with the task number filled in."""
    section = OVERVIEW.read_text(encoding='utf-8').split('<a id="ai-task-prompt"></a>', 1)[1].split('\n<a id="', 1)[0]
    blocks = re.findall(r'```text\n(.*?)\n```', section, re.S)
    return re.sub('<任务编号[^>]*>', task_id, '\n\n'.join(blocks))


def main():
    """Writes or checks the generated view, or prints one task."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true', help='fail when the ledger is inconsistent or the view is stale')
    parser.add_argument('--task', help='print admission, evidence and scope of one task')
    parser.add_argument('--brief', action='store_true', help='with --task: bounded stage and authority index')
    parser.add_argument('--focus', choices=['contract', 'source', 'facts', 'tests', 'deps'], help='one topic of --task')
    parser.add_argument('--fact', help='one SIM-xxx row with --task and --focus facts')
    parser.add_argument('--section', help='read one explicit anchor in a top-level component document, FILE.md#ID')
    parser.add_argument('--prompt', action='store_true', help='with --task, print the AI prompt instead')
    parser.add_argument('--next', action='store_true', help='cards that can start now; with --task, the next step of one card')
    parser.add_argument('--design', action='store_true', help='with --task: start the short design that precedes production code')
    parser.add_argument('--check-design', type=Path, metavar='FILE', help='with --task: check a design before coding')
    parser.add_argument('--objections', action='store_true', help='fence objections for the architecture owner')
    parser.add_argument('--objection-template', action='store_true', help='with --task: start a fence objection')
    parser.add_argument('--risk-template', metavar='RULE', help='with --task: start or revise an AI decision record')
    parser.add_argument('--decision', help='print the state, blocked scope and options of one decision')
    parser.add_argument('--check-decisions', action='store_true',
                        help='check decisions, approvals and task states; exit 1 on a contradiction')
    parser.add_argument('--check-changes', action='store_true',
                        help='classify authority changes against a trusted base; exit 2 when a person must review')
    parser.add_argument('--base', help='trusted base commit for --check-changes (default: merge base with origin/main)')
    parser.add_argument('--replay', type=Path,
                        help='with --check-decisions, apply the current rules to another ledger file')
    parser.add_argument('--json', action='store_true', help='print decision_governance/1 JSON instead of text')
    args = parser.parse_args()
    # Options that only make sense together are rejected instead of being ignored.
    for key in ('task', 'fact', 'section', 'decision', 'risk_template'):
        if getattr(args, key) == '':
            parser.error(f'empty {key} argument')
    if args.fact and args.focus != 'facts':
        parser.error('--fact needs --focus facts')
    views = (args.brief, args.focus, args.prompt, args.risk_template, args.design, args.check_design, args.objection_template)
    if sum(map(bool, (*views, args.next and args.task))) > 1 or (any(views) and not args.task):
        parser.error('choose one task view with --task')
    if sum(map(bool, (args.check, args.task, args.decision, args.section, args.check_decisions, args.check_changes,
                     args.objections, args.next and not args.task))) > 1:
        parser.error('choose one query or check per invocation')
    if args.replay and not args.check_decisions:
        parser.error('--replay needs --check-decisions')
    if args.base and not args.check_changes:
        parser.error('--base needs --check-changes')
    if args.json and (any(views) or not (args.next or args.task or args.objections or args.check_decisions or args.check_changes)):
        parser.error('--json works with --next, --task, --objections, --check-decisions and --check-changes')
    if args.section:
        try:
            print(read_section(args.section))
        except ValueError as error:
            parser.error(str(error))
        return 0
    data = load()
    if args.decision:
        base, _ = governance.trusted_base()
        card = governance.decision_card(args.decision, data, governance.load_at(base) if base else None)
        if card is None:
            print(f'未登记的裁决编号 {args.decision}：正式批准见 CD-xx、CD-ROLE-xx、AE-xx，登记事项见 LD-xx，'
                  '列表见 docs/SIM_Claimable_Tasks.md', file=sys.stderr)
            return 1
        print(card)
        return 0
    if args.check_decisions or args.check_changes:
        return governance_command(args, plain(data))
    if args.objections:
        rows = data.get('fence_objections') or {}
        print(json.dumps(rows, ensure_ascii=False, indent=2) if args.json else
              '\n\n'.join(render_objection(key, row) for key, row in rows.items()) or '没有围栏异议')
        return 0
    if args.next and not args.task:
        # Claims live on the remote; deliver.py next adds them.
        view = next_view(data, {})
        print(json.dumps(view, ensure_ascii=False, indent=2) if args.json else render_next(view))
        return 0
    if args.task:
        if args.task not in data['tasks']:
            print(f'unknown task {args.task}', file=sys.stderr)
            return 1
        base, _ = governance.trusted_base()
        trusted = governance.load_at(base) if base else None
        policy = governance.delegation(data)
        if policy and (not trusted or governance.differs(policy, governance.delegation(trusted)) or any(not governance.same_authority(data, trusted, key)
                                         for key in policy['routes'] if governance.route(data, key))):
            print('授权未核实或有改动，任务卡不采用候选授权，先核对 --check-changes。', file=sys.stderr)
            policy.clear()
        if args.objection_template:
            print(json.dumps(objection_template(args.task), ensure_ascii=False, indent=2))
            return 0
        if args.design:
            head = governance.commit_of('HEAD')
            print(json.dumps(rules.design_template(args.task, data, start_stage(args.task, data), head), ensure_ascii=False, indent=2))
            return 0
        if args.check_design:
            return check_design(args.task, args.check_design, trusted or data)
        if args.json or args.next:
            view = material(args.task, data)
            print(json.dumps(view, ensure_ascii=False, indent=2) if args.json else render_material(view))
            return 0
        if args.brief or args.focus:
            try:
                print(brief(args.task, data) if args.brief else focus(args.task, data, args.focus, args.fact))
            except ValueError as error:
                parser.error(str(error))
            return 0
        if args.risk_template:
            key = args.risk_template.upper()
            spec = governance.route(data, key)
            if key not in policy.get('local_rules', {}) and (spec.get('mode') not in ('L1', 'L2', 'SPLIT')
                                                            or args.task not in spec['tasks']):
                print('没有匹配的可信授权。不得自行决定外部结果。', file=sys.stderr)
                return 2
            _, log = governance.risk_log(data)
            entry = dict.fromkeys(governance.EVENT_FIELDS, '')
            entry.update(task=args.task, rule=key, version=policy['version'], state='PLANNED', commit=None,
                         previous=log.get((args.task, key), {}).get('id'))
            tags = governance.evidence_tags(data, key)
            if tags:
                print('验证报告逐项填写实测结果与用例  ' + ' '.join(tags), file=sys.stderr)
            print(json.dumps(entry, ensure_ascii=False, indent=2))
            return 0
        print(prompt(args.task) if args.prompt else task_card(args.task, data))
        return 0
    found = problems(data)
    if found:
        print('\n'.join(found), file=sys.stderr)
        return 1
    text = render(data)
    risks = render_risks(data)
    if args.check:
        if not RISKS.is_file() or RISKS.read_text(encoding='utf-8') != risks:
            print('SIM_AI_Decision_and_Risk_Record.md is stale: run task_board.py', file=sys.stderr)
            return 1
        if not VIEW.is_file() or VIEW.read_text(encoding='utf-8') != text:
            print('SIM_Claimable_Tasks.md is stale: run task_board.py', file=sys.stderr)
            return 1
        print('claimable task view: PASS')
        return 0
    RISKS.write_text(risks, encoding='utf-8')
    VIEW.write_text(text, encoding='utf-8')
    print(f'wrote {VIEW.relative_to(COMPONENT)}')
    return 0


def check_design(task_id, path, data):
    """Checks a design against the scope of the trusted ledger and the architecture rules, before any code exists."""
    sys.path.insert(0, str(COMPONENT / 'services/multisim/test/cases/architecture'))
    import check_structure
    try:
        design = json.loads(path.read_text(encoding='utf-8'))
    except (OSError, ValueError) as error:
        print(f'无法读取设计 {path}：{error}', file=sys.stderr)
        return 1
    found = rules.design_problems(design, task_id, data, check_structure)
    print(rules.render(found) if found else f'{task_id} 设计检查通过，可以在 {design["stage"]} 范围内继续编码，不需要等待确认')
    return 1 if found else 0


def render_material(view):
    """Renders the next step of one card."""
    lines = [f"{view['task']} {view['title']}（{view['owner']}）", f"下一步  {view['next']}",
             '完成范围  ' + '；'.join(f'{name} {value}' for name, value in view['completion'].items() if name != 'stages')]
    lines += [f'  T3 还差  {text}' for text in view['stages']['T3'][1]] if view['stages']['T3'][0] in ('BLOCKED', 'AFTER_T2') else []
    lines += [f'  证据缺口  {text}' for text in view['evidence_gaps']]
    lines += [f'  其他任务移交  {text}' for text in view['handed_over']]
    lines += [f"规则  {row['rule']}：{row['source']}" for row in view['rules']]
    return '\n'.join(lines)


def governance_command(args, data):
    """Runs the decision consistency or change check and prints text or JSON."""
    if args.check_changes:
        _, base, found, source = governance.check_changes(args.base)
        result = governance.report('check-changes', found, base=base, base_source=source)
        header = f"authority changes against {base or '无可信基线'}（{source}）: {result['status']}"
    else:
        if args.replay:
            try:
                replayed = json.loads(args.replay.read_text(encoding='utf-8'))
                replayed['decision_register']['items']
            except (OSError, ValueError, KeyError, TypeError) as error:
                # An unreadable file is not a finding about decisions; 1 is reserved for violations.
                print(f'无法回放 {args.replay}：{error}', file=sys.stderr)
                return 2
            # The rules and the decision catalogue are the current ones; tasks and items come from the replayed file.
            for key in ('formal_decisions', 'historical_proposals', 'governance'):
                default = data['decision_register'].get(key, {})
                if key == 'governance':
                    # Older deliveries cannot retrospectively use a later grant.
                    default = {k: v for k, v in default.items() if k != 'delegation'}
                replayed['decision_register'].setdefault(key, default)
            # Older ledgers lack the blocked stages; the current register states them for the same items.
            for key, item in replayed['decision_register']['items'].items():
                current = data['decision_register']['items'].get(key, {})
                item.setdefault('blocked_stages', current.get('blocked_stages', governance.DEFAULT_STAGES))
            data = replayed
        found = governance.consistency(data, sources=not args.replay)
        if args.replay:
            # Findings point into the replayed file, not into the live ledger.
            for row in found:
                row['file'] = str(args.replay) if row['file'] == governance.TASKS_PATH else row['file']
        result = governance.report('check-decisions', found, ledger=str(args.replay or TASKS.relative_to(COMPONENT)))
        header = f"decision consistency: {result['status']} ({len(found)} findings)"
    print(json.dumps(result, ensure_ascii=False, indent=2) if args.json else governance.render(found, header))
    return result['exit_code']


if __name__ == '__main__':
    sys.exit(main())
