"""
Rules of the delivery path, without side effects: what a task may change, its design and handoff note, claims,
independent review sessions and receipts.

deliver.py applies them from the trusted base. Every finding names the rule, the place, the registered source of the
rule and a correction that stays inside the current boundaries. The architecture rules themselves live in
check_structure.py, the ledger and the documents that each finding cites; this module never defines a second copy.
"""
import copy
import datetime
import fnmatch
import hashlib
import json
import random
import re

PREFIX = 'telephony_core_service/'
LEDGER = PREFIX + 'docs/SIM_Migration_Tasks.json'
NOTES = PREFIX + 'docs/deliveries/'
# The only files of a delivery record: a design, numbered notes with their receipts and explaining documents.
RECORD = re.compile(re.escape(NOTES) + r'(?P<task>[A-Za-z0-9.-]+)/(?:(?P<number>\d{3})(?P<receipt>\.review)?\.json|design\.json|[a-z0-9_]{1,40}\.md)')
SIM = 'services/multisim/'
TEST = SIM + 'test/'
STAGES = ('T1', 'T2', 'T3', 'T4')
SOURCE_SUFFIXES = ('.c', '.cc', '.cpp', '.h', '.hpp')
# Written by task_board.py; the only files besides the receipt that may change after the review.
STATUS_VIEWS = {PREFIX + 'docs/SIM_Claimable_Tasks.md', PREFIX + 'docs/SIM_AI_Decision_and_Risk_Record.md'}
GENERATED = STATUS_VIEWS | {PREFIX + TEST + 'docs/Test_Flow_Traceability.md', PREFIX + TEST + 'docs/test_flow_catalog.json',
                            PREFIX + TEST + 'cases/sources.gni'}
# Source lists every task may extend with its own files (admission_rules.registration of the ledger).
REGISTRATION = {PREFIX + path for path in (SIM + 'BUILD.gn', 'sim_target_sources.gni', TEST + 'BUILD.gn',
                                           TEST + 'framework/component_sources.gni', TEST + 'framework/internal/host/BUILD.gn')}
EVIDENCE = PREFIX + TEST + 'docs/evidence/'
# Production and platform code. Engineering work never touches it; a card only inside its scope.
ENGINEERING_SCOPE = ('AGENTS.md', '.gitignore', PREFIX + 'AGENTS.md', PREFIX + 'docs/', PREFIX + TEST)
LEDGER_FREE_KEYS = {'date', 'ai_decisions', 'legacy_test_claims', 'fence_objections'}
DELIVERY_TOOLS = {PREFIX + TEST + 'scripts/' + name for name in (
    'deliver.py', 'delivery_rules.py', 'task_board.py', 'decision_governance.py', 'gate_inputs.py', 'delivery_times.py',
    'read_record/sitecustomize.py')}
RULE_DOCUMENTS = {'AGENTS.md', PREFIX + 'AGENTS.md'} | {PREFIX + 'docs/' + name for name in (
    'MultiSIM_CPP_Coding_Standard.md', 'SIM_Architecture_Decision_and_AI_Authority_Guide.md', 'SIM_Migration_Overview.md')}
MULTI_CARD = ('sparse_sim_id', 'slot', 'identity_generation', 'card_swap', 'late_reply', 'stop_drain')
SCOPES = ('NONE', 'PARTIAL', 'COMPONENT', 'HOST')
UNOWNED = '未登记给任何任务'
# Ledger states that only an accepted review may produce.
REVIEWED_STATES = ('REUSE_HOST_SAMPLE_PRODUCT_OPEN', 'ACCEPTED')
ABSENT = object()
EXPECTATION = re.compile(r'\b(?:EXPECT|ASSERT)_\w+\(|\bTEST(?:_F|_P)?\(|\bADD_FAILURE|"expected"|\bExpectRows?\(')


def problem(rule, where, message, basis, fix):
    """Builds one finding: rule, place, reason, where the rule is defined and a correction inside the boundaries."""
    return {'rule': rule, 'where': where, 'message': message, 'basis': basis, 'fix': fix}


def render(found):
    """Formats findings for a developer."""
    return '\n'.join(f"[{row['rule']}] {row['where']}：{row['message']}\n  依据：{row['basis']}\n  处理：{row['fix']}"
                     for row in found)


def is_card(key):
    return bool(re.fullmatch(r'P\d+\.\d+-T\d+', key))


def valid_key(key, ledger):
    """A delivery belongs to a card of the ledger or to one named piece of engineering work."""
    return is_card(key) and key in ledger['tasks'] or bool(re.fullmatch(r'ENG-[a-z0-9]+(?:-[a-z0-9]+)*', key))


def covers(pattern, path):
    """Returns whether a registered path, directory or wildcard contains a component-relative file."""
    return path.startswith(pattern) if pattern.endswith('/') else fnmatch.fnmatchcase(path, pattern)


def shared_row(path, ledger):
    """Returns the shared-file row that registers a component-relative path, or None."""
    return next((row for row in ledger['shared_file_ownership'] if any(covers(p, path) for p in row['paths'])), None)


# ---------------------------------------------------------------------------------------------------- scope

def registration_only(old, new):
    """Returns whether a change only adds quoted source files to lists that already exist."""
    if old is None or new is None:
        return False
    source = re.compile(r'\s*"[^"]+\.(?:c|cc|cpp|h|hpp)",\s*')
    before, after = old.splitlines(), new.splitlines()
    position = 0
    for line in after:
        if position < len(before) and line == before[position]:
            position += 1
        elif not source.fullmatch(line):
            return False
    return position == len(before)


def merge_records(old, ours, theirs, path=''):
    """
    Merges a register that two cards changed. Returns (merged value, conflicting fields).

    Entries, fields and appended rows of different cards join; one field changed twice stays a conflict.
    """
    if ours == theirs or theirs == old:
        return ours, []
    if ours == old:
        return theirs, []
    if path == 'date':
        return max(ours, theirs), []
    if all(isinstance(side, dict) for side in (old, ours, theirs)):
        merged, clashes = {}, []
        for name in [*theirs, *[name for name in ours if name not in theirs]]:
            value, found = merge_records(*(side.get(name, ABSENT) for side in (old, ours, theirs)), f'{path}.{name}'.lstrip('.'))
            clashes += found
            if value is not ABSENT:
                merged[name] = value
        return merged, clashes
    if all(isinstance(side, list) and side[:len(old)] == old for side in (ours, theirs) if isinstance(old, list)) \
            and isinstance(old, list):
        return theirs + ours[len(old):], []
    return theirs, [path]


def merge_sources(old, ours, theirs):
    """Joins source files that two cards added to the same lists, or returns None when a side changed more than that."""
    if not registration_only(old, ours) or not registration_only(old, theirs):
        return None
    lines, added = old.splitlines(), {}
    for side in (ours, theirs):
        position = 0
        for line in side.splitlines():
            if position < len(lines) and line == lines[position]:
                position += 1
            else:
                added.setdefault(position, set()).add(line)
    joined = [line for position in range(len(lines) + 1)
              for line in [*sorted(added.get(position, ())), *lines[position:position + 1]]]
    return '\n'.join(joined) + '\n'


def may_edit(key, row):
    """
    Returns whether the registered editors of a shared file include a card.

    A clause without task numbers describes a kind of change; the independent review then judges whether it applies.
    """
    for clause in re.split('[；;]', row['editors']):
        if re.match('仅', clause.strip()) or re.search('只消费|只复用|只读', clause):
            continue
        named = re.findall(r'P\d+(?:\.\d+)?(?:-T\d+)?', clause)
        if not named or any(key == name or key.startswith((name + '.', name + '-')) for name in named):
            return True
    return False


def own_files(files):
    """Leaves out what every delivery changes: generated views, the ledger, source lists and delivery records."""
    return [path for path in files if path not in GENERATED | REGISTRATION | {LEDGER} and not path.startswith(NOTES)]


def unowned_test(path, ledger):
    """
    Returns whether a file is a test source that neither a card nor a shared row registers.

    A card that changes an interface has to adapt the tests that use it. The architecture rules are no such tests.
    """
    return (re.fullmatch(re.escape(TEST) + r'cases/(?!architecture/).+\.(?:cpp|h)', path) is not None
            and shared_row(path, ledger) is None
            and not any(covers(p, path) for task in ledger['tasks'].values() for p in task.get('permitted_scope', [])))


def owners_of(path, ledger, key):
    """Names who may change a file outside the scope of a card."""
    cards = [name for name, task in ledger['tasks'].items() if name != key
             and any(covers(p, path) for p in task.get('permitted_scope', []))]
    row = shared_row(path, ledger)
    names = ([f"共享登记“{row['files']}”（可改任务：{row['editors']}）"] if row else []) + cards[:4]
    return '、'.join(names) or UNOWNED


def reserved_problems(key, files, reserved):
    """Engineering work stays with the files that its claim announced to the others."""
    outside = [path for path in files if path not in GENERATED | {LEDGER} and not path.startswith(f'{NOTES}{key}/')
               and not any(covers(pattern, path.removeprefix(PREFIX)) for pattern in reserved)]
    return [problem('DLV-CLAIM', path, '不在领取时登记的文件中，别人看不到这处并行改动', '任务领取说明 #claim',
                    f'运行 deliver.py renew {key} --files 列出全部预计文件') for path in outside]


def scope_problems(key, files, ledger, design, texts):
    """
    Compares the changed files of a delivery with what its task may change.

    files are repository-relative; texts(path) returns (old, new) content of a file that needs a closer look.
    """
    found, card = [], ledger['tasks'].get(key)
    stated = {row.get('path') for row in (design or {}).get('shared_files', []) if row.get('reason')}
    for path in files:
        name = path.removeprefix(PREFIX)
        if path.startswith(NOTES):
            if path.endswith('.review.json'):
                found.append(problem('DLV-RECEIPT', path, '候选中不能新增、修改或删除审核回执',
                                     '权限指南 #ai-review', '撤销该文件；回执由 deliver.py submit 在独立会话接受后写入'))
            elif not RECORD.fullmatch(path):
                found.append(problem('DLV-NOTE', path, '交付记录目录只放 design.json、NNN.json 和小写英文名的 .md，不建子目录',
                                     '权限指南 #delivery-record', f'改用 deliver.py note {key} 生成的路径'))
            elif not path.startswith(f'{NOTES}{key}/'):
                found.append(problem('DLV-SCOPE', path, '这是另一项任务的交付记录', '权限指南 #ai-review', '只写自己任务目录'))
            continue
        if card is None:
            if not any(covers(rule, path) for rule in ENGINEERING_SCOPE):
                found.append(problem('DLV-SCOPE', path, '工程建设交付不能修改生产或平台代码',
                                     f'{LEDGER} tasks.*.permitted_scope', '为该文件领取拥有它的任务卡，或撤销改动'))
            continue
        row = shared_row(name, ledger)
        if (path in GENERATED or path == LEDGER or path.startswith(EVIDENCE)
                or any(covers(rule, name) for rule in card.get('permitted_scope', []))):
            continue
        if path in REGISTRATION:
            if registration_only(*(texts(path) or (None, None))):
                continue
            found.append(problem('DLV-SCOPE', path, '除登记自己的源文件外还有改动。新增 source_set 或依赖边属于架构围栏',
                                 f'{LEDGER} development_guide.admission_rules.registration',
                                 '只在已有列表中追加自己的文件；确需新依赖边时按 task_board.py --objection-template 提出围栏异议'))
        elif row and may_edit(key, row) or unowned_test(name, ledger):
            if name not in stated:
                label = f"共享文件“{row['files']}”" if row else '没有归属任务的已有测试'
                found.append(problem('DLV-SHARED', path, f'{label}没有在设计中说明影响面',
                                     f'{LEDGER} shared_file_ownership', '在 design.json 的 shared_files 写明 path 和 reason，由独立审核逐项核对'))
        else:
            owners = owners_of(name, ledger, key)
            route = ('由归属任务交付' if owners != UNOWNED else
                     '领取 ENG-<说明> --files <文件>，作为工程建设单独交付' if any(covers(rule, path) for rule in ENGINEERING_SCOPE) else
                     '在交接记录的 remaining 中写明，由架构负责人登记归属')
            found.append(problem('DLV-SCOPE', path, f'不在 {key} 的允许范围内，归属：{owners}',
                                 f'{LEDGER} tasks.{key}.permitted_scope',
                                 f'撤销该改动，改用自己范围内的文件或已有接口；确需修改时{route}'))
    return found


def without_own_entries(key, card, name, section, old):
    """
    Returns a shared section of the ledger without what a card registers there for itself.

    A card leaves the list of tasks without evidence, asks its open questions and describes its own source files. It
    neither puts anything back on that list nor answers a question or changes an existing one.
    """
    if not isinstance(section, dict) or not isinstance(old, dict):
        return section
    section = copy.deepcopy(section)
    if name == 'legacy_evidence_review':
        pending = lambda side: (side.get('compatibility_evidence_migration') or {}).get('pending_tasks') or []
        if key in pending(old):
            section['compatibility_evidence_migration']['pending_tasks'] = [task for task in pending(section) if task != key]
    elif name == 'decision_register':
        section.pop('updated', None)
        section['items'] = {item: row for item, row in (section.get('items') or {}).items()
                            if item in (old.get('items') or {}) or row.get('tasks') != [key] or row.get('resolution')}
    elif name == 'target_reverse':
        section = {path: row for path, row in section.items() if not any(covers(rule, path) for rule in card.get('permitted_scope', []))}
    return section


def ledger_problems(key, old, new):
    """A card edits its own entries of the ledger. Nobody writes the result of an independent review by hand."""
    found, card = [], old['tasks'].get(key)
    for name in sorted(set(old['tasks']) | set(new['tasks'])):
        before, after = old['tasks'].get(name) or {}, new['tasks'].get(name) or {}
        t4 = [(task.get('stage_status') or {}).get('T4') for task in (before, after)]
        if t4[0] != t4[1] or (before.get('status') != after.get('status') and after.get('status') in REVIEWED_STATES):
            found.append(problem('DLV-RECEIPT', f'tasks.{name}', 'T4 和完成状态不能手工填写',
                                 '权限指南 #ai-review', '恢复原值；独立审核接受后由回执推导'))
    if card is None:
        return found
    owned = {'tasks': {key}, 'behavior_facts': set(card.get('sim_ids', []))}
    for name in sorted(set(old) | set(new)):
        if old.get(name) == new.get(name) or name in LEDGER_FREE_KEYS:
            continue
        if name in owned:
            before, after = old.get(name) or {}, new.get(name) or {}
            foreign = [entry for entry in sorted(set(before) | set(after))
                       if before.get(entry) != after.get(entry) and entry not in owned[name]]
        else:
            sides = [without_own_entries(key, card, name, side.get(name), old.get(name)) for side in (old, new)]
            foreign = [''] if sides[0] != sides[1] else []
        found += [problem('DLV-SCOPE', f'{name}.{entry}'.rstrip('.'), f'{key} 只能改自己的任务条目和关联事实',
                          f'{LEDGER} tasks.{key}.sim_ids', '恢复原值，由对应任务更新') for entry in foreign]
    return found


def lost_expectations(old, new):
    """Lists the expectations of a test file that a change altered or removed. Moved lines do not count."""
    rest = [' '.join(line.split()) for line in (new or '').splitlines()]
    lost = []
    for line in (old or '').splitlines():
        text = ' '.join(line.split())
        if not EXPECTATION.search(text):
            continue
        if text in rest:
            rest.remove(text)
        else:
            lost.append(text)
    return lost


# --------------------------------------------------------------------------------------------------- design

def rule_sources(key, ledger):
    """Lists where the rules that apply to a card are defined. It cites them and repeats none."""
    card = ledger['tasks'][key]
    anchor = key.lower().replace('.', '')
    rows = [
        ('架构职责、依赖方向和唯一写者', 'telephony_core_service/AGENTS.md'),
        ('源码分组、依赖边与多卡约束', PREFIX + TEST + 'cases/architecture/check_structure.py'),
        ('任务范围、禁止项与验收', f'{LEDGER} tasks.{key}（task_board.py --task {key} --focus contract）'),
        ('编码与函数注释', PREFIX + 'docs/MultiSIM_CPP_Coding_Standard.md#functions'),
        ('AI 注释围栏', PREFIX + 'docs/MultiSIM_CPP_Coding_Standard.md#ai-comments'),
        ('多卡测试', PREFIX + 'docs/SIM_Test_Engineering_Developer_Guide.md#multi-card-tests'),
        ('兼容行为与反例', PREFIX + 'docs/SIM_Test_Engineering_Developer_Guide.md#behavior-guardrail'),
        ('开发指导', PREFIX + 'docs/SIM_Development_Guide.md' + '#' + anchor),
        ('批准差异', '、'.join(name for name, row in ledger['decision_register']['formal_decisions'].items()
                          if {'ALL', key} & set(row.get('scope_tasks', []))) + '（task_board.py --decision <编号>）'),
    ]
    if card.get('mechanism'):
        rows.append(('可复用机制', f'{LEDGER} tasks.{key}.mechanism（--focus source）'))
    return [{'rule': name, 'source': source, 'how': ''} for name, source in rows]


def design_template(key, ledger, stage, base):
    """Starts the short design of one card. What the card already states is referenced, not copied."""
    card = ledger['tasks'][key]
    return {
        'format': 'task_design/1', 'task': key, 'stage': stage, 'base': base, 'owner': card['owner'],
        'goal': '', 'compatibility_basis': (card.get('compatibility_testing') or {}).get('required_behaviors', []),
        'single_writer': '', 'files': [], 'new_dependencies': [], 'shared_files': [], 'reuse': [],
        'failure_and_concurrency': '', 'rules': rule_sources(key, ledger)[:5],
        'cases': {'positive': [], 'negative': []}, 'multi_card': dict.fromkeys(MULTI_CARD, ''), 'objections': []}


def allowed_targets(name, structure):
    """Returns the GN targets that may compile a file, as registered by the architecture check."""
    target = structure.category(name)
    return {target} if target else set(structure.directory_targets(name))


def is_production(name):
    return name.startswith(SIM) and not name.startswith(TEST) and name.endswith(SOURCE_SUFFIXES)


def design_problems(design, key, ledger, structure):
    """Checks a design before coding: completeness, scope, GN target and dependency direction."""
    where = f'docs/deliveries/{key}/design.json'
    if not isinstance(design, dict) or design.get('format') != 'task_design/1' or design.get('task') != key:
        return [problem('DLV-DESIGN', where, '缺少本任务的设计，或格式不对', '任务准入 T3', f'运行 task_board.py --task {key} --design 生成并填写')]
    found, card = [], ledger['tasks'][key]
    empty = [name for name in ('goal', 'single_writer', 'files', 'failure_and_concurrency', 'compatibility_basis')
             if not design.get(name)]
    empty += [f'cases.{name}' for name in ('positive', 'negative') if not (design.get('cases') or {}).get(name)]
    empty += [f'multi_card.{name}' for name in MULTI_CARD if not (design.get('multi_card') or {}).get(name)]
    empty += [f"rules[{row.get('rule')}].how" for row in design.get('rules') or [{}] if not row.get('how')]
    if empty:
        found.append(problem('DLV-DESIGN', where, '未填写：' + '、'.join(empty), '任务准入 T3', '补全；不适用的多卡项写 N/A 和原因'))
    if design.get('owner') != card['owner']:
        found.append(problem('DLV-DESIGN', where, f"Owner 写成了 {design.get('owner')}，任务归属 {card['owner']}",
                             f'{LEDGER} tasks.{key}.owner', '改回任务的 Owner'))
    files = [row.get('path', '') for row in design.get('files') or []]
    found += scope_problems(key, [PREFIX + path for path in files], ledger, design, lambda path: ('', ''))
    for row in design.get('files') or []:
        path, target = row.get('path', ''), row.get('gn_target')
        if not is_production(path):
            continue
        allowed = allowed_targets(path.removeprefix(SIM), structure)
        if target not in allowed:
            found.append(problem('DLV-GN', path, f'GN 目标 {target} 不能编译该目录的文件',
                                 PREFIX + TEST + 'cases/architecture/check_structure.py directory_targets',
                                 f"改用 {'、'.join(sorted(allowed)) or '该目录已登记的目标'}，或把文件放到该目标已有的目录"))
    for edge in design.get('new_dependencies') or []:
        user, provider = edge.get('from'), edge.get('to')
        if not user or not provider or not structure.allowed_edge(user, provider):
            found.append(problem('DLV-DEPENDENCY', f'{user} -> {provider}', '依赖方向不允许',
                                 PREFIX + TEST + 'cases/architecture/check_structure.py allowed_edge',
                                 '改为依赖契约或类型目标，由 Assembly 装配；认为规则不合理时用 --objection-template 提出异议'))
    return found


def design_drift(design, files, gn):
    """Compares the files a delivery really changed with its design."""
    planned = {row.get('path'): row.get('gn_target') for row in (design or {}).get('files') or []}
    planned.update({row.get('path'): None for row in (design or {}).get('shared_files') or []})
    found = []
    for path in files:
        name = path.removeprefix(PREFIX)
        source = name.endswith(SOURCE_SUFFIXES) and name.startswith(SIM)
        if not source or path in GENERATED:
            continue
        if name not in planned:
            found.append(problem('DLV-DRIFT', path, '实际改动不在设计中', '任务准入 T3', '先更新 design.json 并重新检查，再继续实现'))
        elif is_production(name) and name.endswith(('.c', '.cc', '.cpp')):
            actual = [target for target, row in gn.items() if name.removeprefix(SIM) in row['sources']]
            if actual != [planned[name]]:
                found.append(problem('DLV-DRIFT', path, f"设计写 {planned[name]}，BUILD.gn 实际为 {'、'.join(actual) or '未登记'}",
                                     PREFIX + SIM + 'BUILD.gn', '更新设计或改正登记的 source_set'))
    return found


# ---------------------------------------------------------------------------------------- handoff note, commits

def note_template(key, stages):
    """Starts the handoff note that every delivery carries."""
    return {'format': 'delivery_note/1', 'task': key, 'stages': list(stages), 'done': [], 'scope': 'NONE', 'tests': [],
            'wiring': {'state': 'NOT_WIRED', 'entry': None, 'next_task': None}, 'product': 'NOT_RUN',
            'compatibility_claim': False, 'remaining': [], 'dependency_changes': [], 'next_action': ''}


def stated_stages(key, stages):
    """Returns whether stages are what a card or engineering work can state, and nothing else."""
    return isinstance(stages, list) and bool(stages) and all(stage in (STAGES if is_card(key) else ('ENG',)) for stage in stages)


def reserved_file_problems(key, files):
    """A reservation tells others what will change, so it names files or directories below the component."""
    wrong = [path for path in files if not path.removeprefix(PREFIX).strip('/') or re.search(r'[*?\[\]]', path)]
    return [problem('DLV-CLAIM', f'{key} --files', f"{'、'.join(map(repr, wrong))} 不是具体的文件或目录", '任务领取说明 #claim',
                    '用 --files 列出预计修改的文件，或以 / 结尾的目录')] if wrong else []


def note_problems(note, key, ledger, known_tests, wired):
    """Keeps component results, production wiring and product results apart."""
    where = f'docs/deliveries/{key}/<编号>.json'
    bad = lambda message, fix: problem('DLV-NOTE', where, message, '权限指南 #delivery-record', fix)
    if not isinstance(note, dict) or note.get('format') != 'delivery_note/1' or note.get('task') != key:
        return [bad('缺少本次交付的交接记录，或格式不对', f'运行 deliver.py note {key} 生成并填写')]
    found = [bad(f'{name} 未填写', '写清本次实际完成的内容和下一动作') for name in ('done', 'next_action') if not note.get(name)]
    stages, rest = note.get('stages'), note.get('remaining') or []
    if not stated_stages(key, stages):
        return found + [bad(f'阶段 {stages} 无效', '任务卡填写 T1、T2、T3、T4 中本次覆盖的阶段，工程建设填写 ["ENG"]')]
    if is_card(key):
        if note.get('scope') not in SCOPES:
            found.append(bad(f"完成范围 {note.get('scope')} 无效", '从 ' + '、'.join(SCOPES) + ' 中选择'))
        full = note.get('scope') in ('COMPONENT', 'HOST')
        if full and (not {'T3', 'T4'} & set(stages) or not note.get('tests')):
            found.append(bad('COMPONENT、HOST 需要 T3 或 T4 以及实际执行的用例', '补用例，或把范围改为 PARTIAL'))
        if full and any(row.get('kind') == 'host' for row in rest):
            found.append(bad('仍有未完成的 Host 工作，不能声明 COMPONENT 或 HOST', '把范围改为 PARTIAL'))
        if note.get('scope') == 'HOST' and (any(row.get('kind') == 'wiring' for row in rest)
                                            or (note.get('wiring') or {}).get('state') == 'NOT_WIRED'):
            found.append(bad('仍待接入，不能声明 HOST', '组件已验证但未接入时写 COMPONENT，并写明由哪张任务接入'))
        behaviors = ((ledger['tasks'].get(key) or {}).get('compatibility_testing') or {}).get('required_behaviors')
        if full and behaviors and not note.get('compatibility_claim'):
            found.append(bad(f"完成范围包含已登记的兼容行为 {'、'.join(behaviors)}，但没有声明兼容",
                             'compatibility_claim 填 true，submit 会运行双端、变异和 behavior_evidence.py admit。证据不足时写 PARTIAL'))
        if 'T4' in stages and not full:
            found.append(bad('T4 需要完整的 COMPONENT 或 HOST 范围', '未完成时不要声明 T4'))
    for row in rest:
        blocks = row.get('blocks') or []
        if (row.get('kind') not in ('host', 'wiring', 'product') or not row.get('item')
                or not {row.get('task'), *blocks} <= {*ledger['tasks'], None, key}):
            found.append(bad(f'剩余项不完整：{json.dumps(row, ensure_ascii=False)}', 'kind 为 host、wiring 或 product，task 和 blocks 填真实任务编号'))
    wiring = note.get('wiring') or {}
    if wiring.get('state') not in ('NOT_WIRED', 'WIRED', 'N/A'):
        found.append(bad('wiring.state 无效', '填写 NOT_WIRED、WIRED 或 N/A'))
    if wiring.get('state') == 'WIRED' and not wired:
        found.append(bad('没有其他生产代码引用本次改动的组件，不能写成已接入', '改为 NOT_WIRED，并写明由哪张任务接入'))
    if note.get('product') != 'NOT_RUN':
        found.append(bad('Host 环境不能给出产品结论', 'product 保持 NOT_RUN，产品证据由 P7 任务登记'))
    unknown = sorted(set(note.get('tests') or []) - set(known_tests))
    if unknown:
        found.append(bad(f"用例不存在：{'、'.join(unknown)}", '填写代码中真实存在的“套件.用例”'))
    return found


def message_problems(key, commits):
    """Every commit of a delivery names its task, and a card also the stage it works on."""
    mark = re.compile(re.escape(f'[{key}]') + (r'\[T[1-4]\]' if is_card(key) else ''))
    return [problem('DLV-COMMIT', commit[:12], '提交说明没有任务编号' + ('和阶段' if is_card(key) else ''), '统一提示词 #ai-task-prompt',
                    f'在说明中加入 [{key}]' + ('[T3] 这样的阶段标记' if is_card(key) else '')) for commit, text in commits
            if not mark.search(text)]


# --------------------------------------------------------------------------------------------- review level, checks

def is_record(path):
    """Returns whether a file only records state or documents and carries no rule, code, gate or input of a gate."""
    data = path not in GENERATED and re.fullmatch(re.escape(PREFIX + TEST) + r'docs/[^/]+\.json', path)
    return path not in RULE_DOCUMENTS and not data and path.startswith((PREFIX + 'docs/', PREFIX + TEST + 'docs/'))


def review_level(files, note=None):
    """Records and documents get a light independent review, code and a declared completion a full one."""
    complete = note and ('T4' in note.get('stages', []) or note.get('scope') in ('COMPONENT', 'HOST'))
    return 'light' if all(is_record(path) for path in files) and not complete else 'full'


def variants_of(key, data):
    """
    Lists the code variants that have to be detected before a card may claim compatibility.

    The registered command of a card is protected and may be older than its evidence rows, but admission asks for every
    variant of the rows. So both are run.
    """
    commands = ((data['tasks'].get(key) or {}).get('compatibility_testing') or {}).get('commands') or {}
    named = re.search(r'--filter\s+(\S+)', commands.get('mutation') or '')
    rows = [row for fact in data['behavior_facts'].values() for row in fact.get('compatibility_evidence') or [] if row.get('task_id') == key]
    return list(dict.fromkeys([*(named[1].split(':') if named else []), *(name for row in rows for name in row.get('mutations') or [])]))


def checks_for(files, key=''):
    """Selects the gates that the changed files need. An unknown file runs everything."""
    # A card changes facts of the ledger, engineering work also its rules, and most self-tests read those.
    need = {'technical'} if LEDGER in files and key.startswith('ENG-') else set()
    for path in files:
        name = path.removeprefix(PREFIX)
        if is_record(path) or path in RULE_DOCUMENTS or path == PREFIX + TEST + 'README.md':
            need.add('integrity')
            if not path.startswith(NOTES):
                need.add('documents')
        elif path in DELIVERY_TOOLS or name.startswith(TEST + 'cases/internal/infrastructure/'):
            need |= {'integrity', 'architecture', 'technical'}
        elif name.startswith(TEST + 'cases/architecture/'):
            need |= {'integrity', 'architecture', 'technical'}
        elif name.startswith(TEST + 'cases/target/'):
            need.add('target')
        elif name.startswith(SIM) and not name.startswith(TEST) or name == 'sim_target_sources.gni':
            need |= {'target', 'both'}
        elif path == PREFIX + TEST + 'cases/sources.gni':
            need.add('integrity')
        else:
            need |= {'target', 'legacy', 'both'}
    # A complete run of one backend consists of its own part and these. Each is a check of its own, so that none runs twice.
    if need & {'target', 'legacy'}:
        need |= {'architecture', 'technical', 'integrity'}
    if 'legacy' in need:
        need.add('legacy_mutation')
    if 'architecture' in need:
        need.add('baseline')
    if 'technical' in need:
        need.discard('documents')
    return ['board', 'changes'] + [name for name in ('integrity', 'documents', 'architecture', 'baseline', 'technical', 'target',
                                                            'legacy', 'legacy_mutation', 'both') if name in need]


# --------------------------------------------------------------------------------------------------- claims

def claim_files(key, ledger):
    """The files a claim reserves: the scope of a card. Shared files are never reserved."""
    return list((ledger['tasks'].get(key) or {}).get('permitted_scope', []))


def stamp(moment):
    return moment.astimezone(datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')


def moment(text):
    return datetime.datetime.strptime(text, '%Y-%m-%dT%H:%M:%SZ').replace(tzinfo=datetime.timezone.utc)


def new_claim(key, stage, holder, base, files, now, hours, claim_id, returned=()):
    """Starts a claim. Reviews that returned the card stay with it until it is delivered, whoever holds it."""
    return {'returned': list(returned), 'format': 'task_claim/1', 'claim_id': claim_id, 'task': key, 'stage': stage, 'holder': holder, 'base': base,
            'files': files, 'state': 'ACTIVE', 'issued_at': stamp(now), 'renewed_at': stamp(now),
            'expires_at': stamp(now + datetime.timedelta(hours=hours))}


def active(claim, now):
    return bool(claim) and claim.get('state') == 'ACTIVE' and moment(claim['expires_at']) > now


def claim_problems(old, new, now):
    """Checks one transition of a claim. The remote ref decides races; this decides meaning."""
    bad = lambda message, fix: [problem('DLV-CLAIM', f"{new.get('task')} 领取", message, '任务领取说明 #claim', fix)]
    if new.get('format') != 'task_claim/1' or not new.get('claim_id') or new.get('state') not in ('ACTIVE', 'RELEASED'):
        return bad('领取记录格式不对', '使用 deliver.py claim、renew 或 release')
    if new['stage'] not in STAGES + ('ENG',) or not moment(new['expires_at']) > moment(new['issued_at']):
        return bad('阶段或有效期无效', '重新运行 deliver.py claim')
    if new['state'] == 'ACTIVE' and (moment(new['expires_at']) <= now
                                     or moment(new['expires_at']) - now > datetime.timedelta(hours=72, minutes=5)):
        return bad('有效期须在未来 72 小时内', '用 --hours 指定不超过 72 的时长')
    if active(old, now) and old['claim_id'] != new['claim_id']:
        state = f"{old['holder']} 持有到 {old['expires_at']}（阶段 {old['stage']}）"
        if old['holder'] != new['holder']:
            return bad(state, '领取 deliver.py next 列出的其他任务，或等其释放、到期')
        if new.get('replaces') != old['claim_id']:
            return bad(state + '，这是你的另一个会话或检出', '让那个会话继续。确认它已不用时加 --replace 接替，旧会话随即失效')
    if old and old['claim_id'] == new['claim_id'] and not active(old, now):
        return bad('原领取已失效，不能续用旧标识', '重新领取，取得新标识')
    return []


def holder_problems(remote, claim_id, now):
    """Only the session that holds the current, unexpired claim may deliver."""
    if active(remote, now) and remote['claim_id'] == claim_id:
        return []
    state = '远端没有领取记录' if not remote else (
        f"远端当前领取标识为 {remote['claim_id'][:8]}（{remote['holder']}，{remote['state']}，到期 {remote['expires_at']}）")
    return [problem('DLV-CLAIM', '任务持有权', state + '，与本地不符或已失效', '任务领取说明 #claim',
                    '不要提交旧结果。重新运行 deliver.py claim；已被他人领取时改领其他任务')]


def claim_conflicts(new, others, now):
    """Returns the active claims that reserve the same files. Shared registrations never conflict."""
    def same(left, right):
        left, right = left.rstrip('/'), right.rstrip('/')
        return left == right or left.startswith(right + '/') or right.startswith(left + '/')
    found = []
    for other in others:
        if other['task'] == new['task'] or not active(other, now):
            continue
        files = sorted({path for path in new['files'] for taken in other['files'] if same(path, taken)})
        if files:
            found.append(problem('DLV-CLAIM', '、'.join(files), f"{other['task']}（{other['holder']}）正在修改",
                                 '任务领取说明 #claim', '改领其他任务，或等对方交付后再领取'))
    return found


def completion_problems(key, scope, old, new, claimed):
    """
    A receipt that completes a migration card needs what a ledger entry for T3 needs.

    The trusted change check compares the T2 and T3 commits (GOV-15) once the ledger states T3, so the ledger has to.
    """
    before, after = old['tasks'].get(key) or {}, new['tasks'].get(key) or {}
    if (scope not in ('COMPONENT', 'HOST') or before.get('task_kind') != 'BUSINESS_MIGRATION' or claimed(before, 'T3')
            or claimed(after, 'T3')):
        return []
    return [problem('DLV-EVIDENCE', f'tasks.{key}.stage_status.T3', '整卡或组件完成，但台账没有登记 T3 完成和提交顺序',
                    '权限指南“T2、T3 和 T4 的提交证据”', '提交实现后，在台账登记 stage_status.T3 和 admission.stage_evidence 的 '
                    't2_commit、t3_commit，再单独提交；尚未完成时 scope 写 PARTIAL')]


def stage_problems(key, stage, ledger, board):
    """Returns why a stage cannot start yet. Early stages never wait for the whole card."""
    if not is_card(key):
        return []
    states = board.admission(key, ledger)
    state, reasons = states[stage]
    done = (ledger['tasks'][key].get('stage_status') or {}).get('T3')
    allowed = {'T1': ('OPEN',), 'T2': ('OPEN', 'LEGACY_ONLY'), 'T3': ('OPEN', 'OPEN_PARTIAL', 'COMPONENT_DONE', 'HOST_PARTIAL'),
               'T4': ('REVIEW_READY',)}[stage]
    if state in allowed or stage == 'T4' and done and states['T3'][0] != 'BLOCKED':
        return []
    earlier = [name for name in STAGES[:STAGES.index(stage)] if states[name][0] in ('OPEN', 'LEGACY_ONLY')]
    fix = f"先做 {'、'.join(earlier)}" if earlier else '改领 deliver.py next 列出的任务'
    if state in ('HOST_DONE', 'ACCEPTED'):
        fix = '改领其他任务。确需再改本卡代码时领取 T4，在台账 admission.host_remaining 写明要做的事，以 T3、T4 交付'
    if state == 'AFTER_T2':
        fix = f'先领取 T2 补齐刻画，再运行 deliver.py renew {key} --stage T3'
    return [problem('DLV-STAGE', f'{key} {stage}', f'{board.LABELS[state]}：' + ('；'.join(reasons) or '见任务卡'),
                    f'{LEDGER} development_guide.admission_rules', fix)]


# ---------------------------------------------------------------------------------- independent session and receipt

# ai-review:begin  Who may review and what a verdict has to prove. Changes need the architecture owner.
# The only inputs besides the request that a review session may receive; both are constant and tell nothing new.
RESUME_TEXT = '会话曾被中断。没有新的信息或授权，请按最初的要求继续，并给出结论。'
CORRECT_TEXT = ('结论的 JSON 没有通过格式核对，没有新的信息或授权。请按最初要求的字段重新给出结论：task、stages、base、candidate 与送审事实'
                '一致，commands 只写本会话实际执行过的命令原文，items 按每个 digest 写全带编号的标记，每个标记后写依据，'
                '[closed n] 和 [mutation n] 各写出真实用例。spot_check、broken_on_purpose 和 full_runs 按送审事实填写，'
                '缺少的步骤先补做。判断只取决于你已核实的证据。')
# Client events; every other text in a review session comes from a person or another session.
AUTOMATIC = ('task-notification', 'auto-continuation')
CLIENT_TEXT = ('<system-reminder>\n<tools-used-before-summary>', '[Image: ')
# What the client itself records. A session that a person starts may show nothing else.
CLIENT_ATTACHMENTS = {
    'agent_listing_delta', 'auto_mode', 'auto_mode_rules', 'batching_reminder_sent', 'command_permissions', 'compact_file_reference',
    'credential_org', 'critical_system_reminder', 'date', 'deferred_tools_delta', 'deferred_tools_record', 'edited_text_file',
    'environment', 'hook_success', 'instructions', 'invoked_skills', 'mcp_instructions_delta', 'model', 'prompt_snapshot',
    'queued_command', 'remote_session_change', 'session_context', 'silent_turn_reminder', 'skill_listing', 'task_status',
    'thinking_drop', 'total_tokens_reminder'}
# These tags stand for several lines, gaps or cases and are answered one by one.
ITEMS_TEXT = ('受保护改动，逐项结论写入 items。reason 写全每项列出的方括号标记，每个标记后写依据。带编号的标记逐个对应，'
              '[removed n]、[alone n]、[together n] 可以合写成 [removed 1-6]，[closed n] 和 [mutation n] 各自写出真实的“套件.用例”。'
              '[own_source] 表示批准来源的文件由本候选写入，写明仓外的原始确认：')
# Tags whose text is quoted from the trusted base. No other tag carries a text that the candidate could choose.
QUOTED = ('removed', 'closed', 'mutation', 'impact', 'editors', 'approval', 'gate')
NUMBERED = ('removed', 'closed', 'mutation', 'alone', 'together')
TAG = re.compile(r'\[(\w+)(?: (\d+)(?:\s*[-~至]\s*(\d+))?)?\]')


def session_text(row):
    content = (row.get('message') or {}).get('content')
    if isinstance(content, str):
        return content
    return '\n'.join(part.get('text', '') for part in content or [] if isinstance(part, dict) and part.get('type') == 'text')


def outside_text(row):
    """Returns what a person, another session or a loaded instruction told the reviewer in one record, or None."""
    kind = (row.get('origin') or {}).get('kind') if isinstance(row.get('origin'), dict) else None
    if row.get('type') == 'attachment':
        part = row.get('attachment') or {}
        origin = part.get('origin').get('kind') if isinstance(part.get('origin'), dict) else None
        if part.get('type') == 'queued_command' and not part.get('commandMode') == origin == 'task-notification':
            return str(part.get('prompt'))
        if part.get('type') == 'hook_additional_context' or part.get('type') == 'hook_success' and part.get('content'):
            return str(part.get('content'))
        if str(part.get('type')).endswith('_in_ide'):
            return '编辑器中的内容'
        if part.get('type') == 'instructions' and any(entry.get('type') != 'Managed' for entry in part.get('files') or [{}]):
            return '自动载入的指令文件'
        return None
    content = (row.get('message') or {}).get('content')
    parts = [part for part in content if isinstance(part, dict)] if isinstance(content, list) else []
    if row.get('type') == 'assistant':
        return 'AskUserQuestion 的回答' if any(part.get('name') == 'AskUserQuestion' for part in parts) else None
    if row.get('type') != 'user':
        return None
    text = session_text(row)
    results = [part for part in parts if part.get('type') == 'tool_result']
    if results:
        refused = [json.dumps(part.get('content'), ensure_ascii=False) for part in results if part.get('is_error')]
        return text or next((entry for entry in refused if 'the user said:' in entry), None)
    client = row.get('isMeta') and not kind and (row.get('sourceToolUseID') or text.startswith(CLIENT_TEXT))
    return None if row.get('isCompactSummary') or kind in AUTOMATIC or client else text


def session_facts(rows, prompt, directory, by_hand=False):
    """
    Reads a session record and returns (problems, facts).

    An independent session starts from the review prompt alone, in the review checkout, and receives nothing else from
    a person or another session. Names, models and mail addresses prove nothing and are not used. by_hand tells that a
    person started the session, so that a kind of attachment which this tool does not know may be their words.
    """
    bad = lambda message: problem('DLV-SESSION', '审核会话', message, '权限指南 #ai-review', '启动一个全新会话重新审核')
    found, given, calls, order, last = [], [], {}, [], ''
    for row in rows:
        if row.get('isSidechain'):
            continue
        if row.get('forkedFrom'):
            found.append(bad('会话由另一个会话派生，继承了它的上下文'))
            break
        content = (row.get('message') or {}).get('content')
        parts = [part for part in content if isinstance(part, dict)] if isinstance(content, list) else []
        for part in parts:
            if part.get('type') == 'tool_use' and part.get('name') == 'Bash':
                order.append(part['id'])
                calls[part['id']] = {'command': part['input'].get('command', ''), 'ok': None}
            elif part.get('type') == 'tool_result' and part.get('tool_use_id') in calls:
                calls[part['tool_use_id']]['ok'] = not part.get('is_error')
        if row.get('type') == 'assistant':
            last = session_text(row) or last
        text, kind = outside_text(row), (row.get('attachment') or {}).get('type')
        if by_hand and text is None and row.get('type') == 'attachment' and kind not in CLIENT_ATTACHMENTS:
            text = f'未知附件 {kind}'
        if text is not None:
            given.append((text, row.get('cwd')))
    if not found and (not given or given[0][0].strip() != prompt.strip() or given[0][1] != directory):
        found.append(bad('会话不是从本次审核底稿、在审核检出中开始的'))
    extra = [text.strip() for text, _ in given[1:] if text.strip() not in (RESUME_TEXT, CORRECT_TEXT)]
    if not found and extra:
        found.append(bad(f'审核过程中收到了底稿以外的输入：{extra[0][:60]}'))
    commands = [calls[name] for name in order]
    if not commands:
        found.append(bad('会话没有执行任何核实命令'))
    return found, {'verdict': last_json(last), 'commands': commands}


def last_json(text):
    """Returns the last JSON object of a reply, or None."""
    for block in reversed(re.findall(r'```(?:json)?\s*\n(.*?)\n```', text or '', re.S)):
        try:
            value = json.loads(block)
        except ValueError:
            continue
        if isinstance(value, dict):
            return value
    return None


def tags(item):
    """Returns {(kind, number): text} of everything a reviewer has to confirm for one protected change."""
    found, count = {}, {}
    for tag in item['requires']:
        kind, _, text = tag[1:].partition(']')
        count[kind] = count.get(kind, 0) + 1
        found[kind, count[kind] if kind in NUMBERED else None] = text.strip()
    return found


# A card adds its own scenario and its own wrong changes to these registers.
REGISTERS = {PREFIX + TEST + 'config/' + name for name in ('backend_capabilities.json', 'behavior_mutations.json')}


def only_adds(old, new):
    """
    Tells whether a register keeps its fields and all its entries as they were and at most lists new ones.

    A second entry with the id of an earlier one replaces it for the scripts that look entries up by id, so it is no addition.
    """
    try:
        old, new = json.loads(old), json.loads(new)
    except (TypeError, ValueError):
        return False
    repeated = lambda names: any(name in names[:index] for index, name in enumerate(names))
    grown = lambda before, after: before == after or (
        isinstance(before, list) and isinstance(after, list) and all(row in after for row in before)
        and not repeated([row['id'] for row in after if isinstance(row, dict) and 'id' in row]))
    return isinstance(old, dict) and isinstance(new, dict) and set(old) == set(new) and all(grown(old[name], new[name]) for name in old)


# A shared C++ file that no case owns: it turns the observations of both backends into the verdict of a comparison.
COMPARATOR = PREFIX + TEST + 'cases/shared/behavior_trace.h'


def ledger_rules(text):
    """Returns the parts of a ledger that the checks apply as rules; the rest is the state of the cards. None if unreadable."""
    try:
        data = json.loads(text)
        return [data['decision_register']['governance'], *(data[name] for name in (
            'development_guide', 'shared_file_ownership', 'shared_file_governance', 'validation'))]
    except (TypeError, ValueError, KeyError):
        return None


def deciding(files, texts):
    """
    Returns the changed files that decide the verdict of a check instead of being what it checks.

    These are the files of the test project except test cases in C++, documents, evidence and generated views: scripts, rules,
    self-tests, settings, expected data, the harness and the comparator of the shared scenarios. The ledger counts when its
    rules change. A register or source list that only grew leaves the checks as they were. texts(path) returns the old and the
    new text.
    """
    found = []
    for path in files:
        if path == LEDGER:
            before, after = map(ledger_rules, texts(path))
            found += [path] if after is None or before != after else []
            continue
        name = path.removeprefix(PREFIX + TEST)
        case = (path != COMPARATOR and name.startswith('cases/') and name.endswith(SOURCE_SUFFIXES)
                and not name.startswith(('cases/architecture/', 'cases/internal/infrastructure/')))
        document = name.endswith('.md') or name.startswith('docs/') and not re.fullmatch(r'docs/[^/]+\.json', name)
        if name == path or path in GENERATED or case or document:
            continue
        if path in REGISTERS and only_adds(*texts(path)) or path in REGISTRATION and registration_only(*texts(path)):
            continue
        found.append(path)
    return found


def request_problems(binding, items, known, folders=(), files=()):
    """
    Keeps words of the writer out of the review request.

    The candidate chooses some names in it: stages, changed files, ledger keys and new test cases. They have a fixed
    form without spaces or sentences; known(path) tells which other file names the trusted base already contains.
    Any other text in a tag is refused unless its kind quotes the trusted base.
    folders are the paths and options of this machine in the request, without the home directory of the account.
    files are the changed files that the request names besides the items.
    """
    name = re.compile(r'[A-Za-z0-9_./+-]{1,200}')
    wrong = [] if is_card(binding['task']) or re.fullmatch(r'ENG-[a-z0-9-]{1,60}', binding['task']) else [binding['task']]
    wrong += [] if stated_stages(binding['task'], binding['stages']) else [binding['stages']]
    for item in items:
        texts = [(tag[1:].partition(']')[0], tag.partition(']')[2].strip()) for tag in item['requires']]
        chosen = [item['target']] + [text for kind, text in texts if kind in ('alone', 'together')]
        wrong += [text for text in chosen if not name.fullmatch(text) and not known(text)]
        wrong += [text for kind, text in texts if text and kind not in (*QUOTED, 'alone', 'together')]
    wrong += [text for text in files if not name.fullmatch(text) and not known(text)]
    wrong += [text for text in folders if not re.fullmatch(r'[A-Za-z0-9_./+=-]{1,300}', text)]
    return [problem('DLV-REQUEST', '送审事实', f'{str(text)[:120]!r} 不能写入审核底稿', '权限指南 #ai-review',
                    '新增的文件名、台账键、用例名和本机缓存目录只用字母、数字和 _ . / + -，阶段填写规定的取值') for text in wrong]


def request(item):
    """Lists one protected change for the review request."""
    lines = [f"- digest {item['digest']}，目标 {item['target']}"]
    lines += [f'    {line}' for line in item.get('detail', [])[:45]]
    return lines + [f"    [{kind}{f' {number}' if number else ''}] {text}".rstrip() for (kind, number), text in tags(item).items()]


def unanswered(item, answer, known_tests):
    """Returns the tags that the reason leaves out, answers without a word or closes without an existing test case."""
    reason, told = str(answer.get('reason') or ''), {}
    marks = list(TAG.finditer(reason))
    for mark, following in zip(marks, [*marks[1:], None]):
        text = reason[mark.end():following.start() if following else None].strip()
        first, last = (int(value) if value else None for value in mark.group(2, 3))
        numbers = range(first, last + 1) if last and mark[1] in ('removed', 'alone', 'together') else [first] if not last else []
        for number in numbers:
            told[mark[1], number] = text
    missing = []
    for kind, number in tags(item):
        text = told.get((kind, number), '')
        proven = kind not in ('closed', 'mutation') or set(re.findall(r'\w+\.\w+', text)) & set(known_tests)
        if not re.search(r'\w', text) or not proven:
            missing.append(f"[{kind}{f' {number}' if number else ''}]" + ('' if proven else ' 需写出当前代码中存在的“套件.用例”'))
    return missing


BROKEN = 3
COMPLETE_RUN = re.compile(r'\bpython[\d.]*\s+(?:-\S+\s+)*["\']?[^\s"\']*(?:'
                          r'test\.py["\']?\s+(?:all|technical|architecture|legacy-mutation)\b|run_architecture\.py|technical\.py(?!.*--only)'
                          r'|test\.py["\']?\s+(?:run|mutation|replay)\b(?!.*--filter))')


SHELL_NAME = re.compile(r'(?<![\w$-])([A-Za-z_]\w*)=("[^"\n]*"|\'[^\'\n]*\'|[^\s;&|"\']*)|\$(?:\{(\w+)\}|(\w+))')


def expanded(command):
    """
    Puts the values that a shell text assigns itself in place of its variables, so that a script name in one is seen.

    It knows neither quotes nor the reach of an assignment as a shell does. So it may only add to what the text itself shows.
    """
    values = {}

    def put(found):
        name, value, *used = found.groups()
        if not name:
            return values.get(used[0] or used[1], found[0])
        values[name] = SHELL_NAME.sub(put, value).strip('"\'')[:2000]
        return found[0]
    return SHELL_NAME.sub(put, command)


def simple_commands(command):
    """Splits a shell text into its single commands, without those that only print a help text."""
    parts = re.split(r'[;&|\n]', re.sub(r'\\\n', ' ', command))
    return [part for part in parts if not re.search(r'\s(?:--help|-h)\b', part)]


def complete_run(command):
    """Tells whether one of the commands in a shell text repeats a whole check. Reading a script or its help does not."""
    everything = r'--filter(?:[ =](?:\*|"\*?"|\'\*?\')|=)(?=[\s;&|]|$)'
    return any(COMPLETE_RUN.search(part) for text in (command, expanded(command))
               for part in simple_commands(re.sub(everything, '', text)))


SMALL_RUN = re.compile(r'(?<!echo )\bpython[\d.]*\s+(?:-\S+\s+)*\S*\b(?:test|technical)\.py["\']?\s(.*)')


def repeats(command, proof):
    """Tells whether a shell text runs one of the check scripts for this very item. Its name in a log or a path is no run."""
    runs = [found[1] for found in map(SMALL_RUN.search, simple_commands(command)) if found]
    return any(proof in re.split(r'[\s"\'=:]+', words) for words in runs)


def spot_check(options, number):
    """Picks the small part of the finished checks that this reviewer repeats: first a check, then one of its parts."""
    chance = random.Random(str(number))
    # The candidate chooses the names of its cases and files; only plain names enter the request.
    options = [row for row in options if re.fullmatch(r'[A-Za-z0-9_./-]{1,200}', row['item'])]
    names = sorted({row['check'] for row in options})
    if not names:
        return None
    check = chance.choice(names)
    return chance.choice(sorted((row for row in options if row['check'] == check), key=lambda row: row['item']))


def own_work_problems(verdict, asked, executed, known_tests):
    """
    Checks what the reviewer had to do itself: the spot check, the broken implementations, the reasons for complete runs.

    asked is {'spot': a row of spot_check or None, 'broken': whether production code changed}.
    """
    bad = lambda message, fix: problem('DLV-VERDICT', '审核结论', message, '权限指南 #independent-review-prompt', fix)
    listed = lambda name: [row for row in verdict.get(name) or [] if isinstance(row, dict)]
    complete, found = listed('full_runs'), []
    if any(complete_run(row['command']) for row in executed) and not any(str(row.get('doubt') or '').strip() for row in complete):
        found.append(bad('重跑了全量检查，没有写明怀疑什么', '在 full_runs 写明检查名和怀疑'))
    if verdict.get('verdict') != 'ACCEPT':
        return found
    spot, answer = asked.get('spot'), verdict.get('spot_check') or {}
    if spot:
        if answer.get('item') != spot['item'] or not any(repeats(row['command'], spot['proof']) for row in executed):
            found.append(bad(f"没有运行抽查项 {spot['item']}", '用送审事实中的命令运行，只看原日志不算，再把 item 和 result 写入 spot_check'))
        elif answer.get('result') != spot['recorded'] and not any(row.get('check') == spot['check'] for row in complete):
            found.append(bad(f"抽查项 {spot['item']} 的结果与记录不一致", f"重跑 {spot['check']} 的全量并写入 full_runs，或退回"))
    proven = {str(row.get('where')) for row in listed('broken_on_purpose')
              if row.get('detected') is True and row.get('where') and row.get('change')
              and set(re.findall(r'\w+\.\w+', str(row.get('case')))) & set(known_tests)}
    if asked.get('broken') and len(proven) < BROKEN:
        found.append(bad(f'改了生产代码，只有 {len(proven)} 处改坏的实现被真实用例发现，至少要 {BROKEN} 处',
                         '在临时副本改坏不同位置，把位置、改法和失败的“套件.用例”写入 broken_on_purpose。发现不了就退回'))
    return found


def carry_problems(facts):
    """
    Lists what forbids to keep an accepted review after main moved. An empty list means that the review still holds.

    facts states the two reviewed commits against the two new ones: conflict, same_change, same_items, same_returns,
    same_level, files (of this change), moved (files that main changed since), related (sources that the change depends on
    or that depend on it), tasks (see concerned_tasks), ledger (the ledger entries that main changed).
    Everything that is not known to be harmless asks for a new review.
    """
    why = []
    if facts['conflict']:
        why.append('合并有冲突，或合并结果不只是两边内容')
    for name, text in (('same_change', '本次改动的内容变了'), ('same_items', '需要逐项核对的受保护改动变了'),
                       ('same_returns', '尚未解决的退回记录变了'), ('same_level', '审核级别变了')):
        if not facts[name]:
            why.append(text)
    for path in sorted(facts['moved']):
        name, record = path.removeprefix(PREFIX), RECORD.fullmatch(path)
        if path in GENERATED or path == LEDGER:
            continue
        if path in facts['files']:
            why.append(f'main 改了本次也改的文件 {path}')
        elif path in facts['related']:
            why.append(f'main 改了本次改动依赖或影响的源码 {path}')
        elif record and record['task'] in facts['tasks']:
            why.append(f'main 改了与本次改动有关的任务的交付记录 {path}')
        elif not (record or path.startswith(EVIDENCE) or path.endswith(SOURCE_SUFFIXES) and path.startswith(PREFIX)
                  and not name.startswith((TEST + 'cases/architecture/', TEST + 'cases/shared/', TEST + 'framework/'))):
            why.append(f'main 改了规则、脚本、构建或其他影响范围不明的文件 {path}')
    for path in facts['ledger']:
        if not (path[0] in ('tasks', 'ai_decisions') and len(path) > 1 and path[1] not in facts['tasks'] or path == ('date',)):
            why.append('main 改了与本次改动有关的台账内容 ' + '.'.join(path))
    return why


def changed_entries(old, new):
    """Returns the paths of the ledger entries that differ: per task, per task of a decision record, else per top-level field."""
    if old is None or new is None:
        return [('ledger',)]
    tasks = {**old.get('tasks', {}), **new.get('tasks', {})}
    found = [('tasks', key) for key in sorted(tasks) if old.get('tasks', {}).get(key) != new.get('tasks', {}).get(key)]
    for key in sorted({*old, *new} - {'tasks', '_source'}):
        if old.get(key) != new.get(key):
            sides = (old.get(key) or [], new.get(key) or [])
            rows = [row for side, other in (sides, sides[::-1]) for row in side if row not in other] if key == 'ai_decisions' else []
            found += [(key, row['task']) for row in rows] if rows and all(row.get('task') for row in rows) else [(key,)]
    return found


def prerequisites(key, data):
    """Returns a card with everything it depends on, directly or through other cards."""
    found, open_ = set(), [key]
    while open_:
        name = open_.pop()
        if name not in found:
            found.add(name)
            open_ += (data['tasks'].get(name) or {}).get('depends_on') or []
    return found


def concerned_tasks(key, own, ledgers):
    """
    Returns the tasks whose ledger entries and records the review of a change relied on.

    These are its own card, every task whose entry the change edits itself (own, see changed_entries), and all that they
    depend on in any of the ledgers. An engineering task has no card, so that only the edited entries name what it is about.
    """
    names = {key, *(path[1] for path in own if len(path) > 1)}
    return set().union(*(prerequisites(name, data) for name in names for data in ledgers))


INCLUDE = re.compile(r'^\s*#\s*include\s*["<]([^">]+)[">]', re.M)


def related_sources(files, sources):
    """
    Returns the sources that a change depends on and those that depend on it, directly or through other files.

    sources is {path: text} of the C++ files of the component. An include names every file whose path ends like it, and a
    header stands for its implementation of the same name: too many files are safe here, one too few is not.
    """
    ends, stems = {}, {}
    for path in sources:
        parts = path.split('/')
        for start in range(len(parts)):
            ends.setdefault('/'.join(parts[start:]), set()).add(path)
        stems.setdefault(parts[-1].rpartition('.')[0], set()).add(path)
    uses = {path: {hit for name in INCLUDE.findall(text)
                   for hit in ends.get(re.sub(r'^(?:\.\.?/)+', '', name), ends.get(name.rpartition('/')[2], ()))}
            for path, text in sources.items()}
    users = {}
    for path, names in uses.items():
        for name in names:
            users.setdefault(name, set()).add(path)
    twins = lambda path: stems.get(path.rpartition('/')[2].rpartition('.')[0], set())
    changed = {path for path in files if path.endswith(SOURCE_SUFFIXES)}
    # A deleted file is no longer in sources; its name still leads to the files that belong to it.
    seeds = changed | {twin for path in changed for twin in twins(path)}

    def reach(step):
        found, open_ = set(seeds), list(seeds)
        while open_:
            for path in step(open_.pop()):
                if path not in found:
                    found.add(path)
                    open_.append(path)
        return found
    below = reach(lambda path: uses.get(path, set()))
    return below | {twin for path in below for twin in twins(path)} | reach(lambda path: users.get(path, set()))


def verdict_problems(verdict, binding, items, executed, known_tests=(), asked=None):
    """Checks that a verdict is about this candidate and answers every protected change separately."""
    bad = lambda message: problem('DLV-VERDICT', '审核结论', message, '权限指南 #ai-review', '重新审核同一候选')
    if not isinstance(verdict, dict):
        return [bad('没有结论')]
    found = [bad(f'{name} 与送审内容不一致') for name, value in binding.items() if verdict.get(name) != value]
    if verdict.get('verdict') not in ('ACCEPT', 'RETURN'):
        found.append(bad('结论只能是 ACCEPT 或 RETURN'))
    if not verdict.get('summary'):
        found.append(bad('缺少结论说明'))
    if verdict.get('verdict') == 'ACCEPT' and verdict.get('blocking'):
        found.append(bad('仍有阻断问题，不能接受'))
    plain = lambda text: ' '.join(str(text).split())
    ran = [plain(row['command']) for row in executed]
    unproven = [text for text in verdict.get('commands') or []
                if not any(plain(text) == command or len(plain(text)) >= 8 and plain(text) in command for command in ran)]
    if unproven or not verdict.get('commands'):
        found.append(bad(f'列出的命令没有在会话中执行：{unproven or "未列命令"}'))
    if verdict.get('verdict') == 'ACCEPT':
        answers = {row.get('digest'): row for row in verdict.get('items') or [] if isinstance(row, dict)}
        for item in items:
            answer = answers.get(item['digest']) or {}
            missing = unanswered(item, answer, known_tests)
            if answer.get('result') != 'ACCEPT' or missing:
                found.append(bad(f"受保护改动 {item['target']} 没有逐项确认：{'、'.join(missing[:8]) or '未接受'}"))
    return found + (own_work_problems(verdict, asked, executed, known_tests) if asked else [])


def after_review_problems(changes, receipt):
    """Only the new receipt and the generated status views may differ between the reviewed and the pushed commit."""
    bad = lambda path, message: problem('DLV-RECEIPT', path, message, '权限指南 #ai-review', '形成新候选并重新审核')
    found = [bad(path, '审核之后又有改动') for state, path in changes
             if path not in STATUS_VIEWS and path != receipt]
    if ('A', receipt) not in changes or not (RECORD.fullmatch(receipt) or {'receipt': None})['receipt']:
        found.append(bad(receipt, '回执必须是任务目录中新增的 NNN.review.json'))
    return found
# ai-review:end


def digest(content):
    return hashlib.sha256(content if isinstance(content, bytes) else content.encode('utf-8')).hexdigest()


# ------------------------------------------------------------------------------------------------ accepted deliveries

def read_deliveries(root):
    """Returns {task: [(note, receipt or None)]} of a docs/deliveries directory, in order."""
    found = {}
    for path in sorted(root.glob('*/[0-9][0-9][0-9].json')) if root.is_dir() else []:
        receipt = path.with_name(path.stem + '.review.json')
        found.setdefault(path.parent.name, []).append(
            (json.loads(path.read_text(encoding='utf-8')),
             json.loads(receipt.read_text(encoding='utf-8')) if receipt.is_file() else None))
    return found


def with_deliveries(data, deliveries):
    """Adds what the independent review receipts prove. The ledger itself never states a review result in advance."""
    for key, rows in deliveries.items():
        state = accepted(rows)
        if state and key in data['tasks']:
            data['tasks'][key]['_delivery'] = state
    return data


# What later readers take from a note.
NOTE_FACTS = {'stages', 'scope', 'remaining', 'wiring', 'product', 'next_action'}


def accepted(rows):
    """Summarizes the accepted deliveries of one task: stages, scope, rest and the reviewed commit."""
    state = {}
    for note, receipt in rows:
        if (not receipt or receipt.get('verdict') != 'ACCEPT' or receipt.get('task') != note.get('task')
                or not receipt.get('candidate') or not NOTE_FACTS <= set(note)):
            continue
        state = {'stages': sorted(set(state.get('stages', [])) | set(note['stages'])),
                 'scope': note['scope'] if note['scope'] != 'NONE' else state.get('scope', 'NONE'),
                 'remaining': note['remaining'], 'wiring': note['wiring'], 'product': note['product'],
                 'next_action': note['next_action'], 'candidate': receipt['candidate']}
    return state


def record_problems(deliveries):
    """Checks the stored pairs of note and receipt. It cannot prove who reviewed; deliver.py audit checks the history."""
    found = []
    for key, rows in deliveries.items():
        for index, (note, receipt) in enumerate(rows, 1):
            if note.get('task') != key or note.get('format') != 'delivery_note/1':
                found.append(f'docs/deliveries/{key}/{index:03d}.json does not belong to {key}')
            if not NOTE_FACTS <= set(note):
                found.append(f'docs/deliveries/{key}/{index:03d}.json lacks {", ".join(sorted(NOTE_FACTS - set(note)))}')
            if receipt and (receipt.get('format') != 'independent_review/1' or receipt.get('task') != key
                            or receipt.get('stages') != note.get('stages') or not receipt.get('session')
                            or not receipt.get('candidate')):
                found.append(f'docs/deliveries/{key}/{index:03d}.review.json does not match its note')
            if not receipt and index < len(rows):
                found.append(f'docs/deliveries/{key}/{index:03d}.json has no receipt but a later delivery exists')
    return found
