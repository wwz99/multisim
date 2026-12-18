#!/usr/bin/env python3
"""
Keeps architecture decisions, their approvals and the AI authority boundary consistent with the task ledger.

The rules read the decision register of docs/SIM_Migration_Tasks.json. Approval is a human act: this module can only
recognise an approval that already exists in a trusted base commit. Everything added by the change under review is a
proposal until a named person accepts it through review.

consistency   contradictions inside one ledger (part of task_board.py --check and of the integrity gate)
changes       authority-relevant changes of a candidate against a trusted base (task_board.py --check-changes)
admission     decision items that keep one task from delivery (used by behavior_evidence.py admit)

Exit codes of the commands built on it: 0 satisfied, 1 a rule is violated, 2 a person or more evidence is needed.
"""
import fnmatch
import json
import re
import subprocess
from pathlib import Path

from _paths import CORE, REPO

FORMAT = 'decision_governance/1'
TASKS = CORE / 'docs/SIM_Migration_Tasks.json'
TASKS_PATH = TASKS.relative_to(REPO).as_posix()
PRODUCTION = CORE / 'services/multisim'
# Decision numbers as they appear in prose and in compact stage values such as CD05_ATOMIC_WRITE.
DECISION_ID = re.compile(r'(?<![A-Za-z0-9])(CD-ROLE-\d+|CD-?\d{2}|AE-\d+|LD-\d+)(?![0-9])')
# A stage value that starts with one of these words claims no completed work.
NOT_DONE = ('AWAIT', 'NOT_STARTED', 'NOT_RUN', 'PARTIAL', 'READY_FOR', 'BLOCKED', 'SOURCE_AUDIT', 'BASELINE_CAPTURED')
CLAIMS_DECISION = re.compile(r'DECIDED|APPROVED|已裁决|已批准')
PENDING = {'DECISION_REQUIRED', 'NEEDS_TEST'}
CLOSED = {'REJECTED', 'SUPERSEDED', 'WITHDRAWN'}
# The approver of a real decision is a person or a role, never the tool that wrote the change.
MACHINE_APPROVER = re.compile(r'\b(ai|claude|gpt|copilot|codex|bot|auto)\b|自动|AI 自', re.IGNORECASE)
TASK_TEXT_FIELDS = ('stage_status', 'claim_notes', 'admission', 'behavior_contracts', 'acceptance_assertions',
                    'compatibility_testing')
TASK_PROTECTED = ('permitted_scope', 'forbidden', 'acceptance_assertions', 'behavior_contracts')

# Rule catalogue: category, Chinese title, whether an AI may correct the data itself, human role, steps.
# Stages an undecided item blocks when its entry does not say otherwise.
DEFAULT_STAGES = ['T3', 'T4']
RULES = {
    'GOV-01': ('AI_FIXABLE', '引用了不存在的裁决编号', True, None,
               ['核对编号拼写；正式裁决见 decision_register.formal_decisions，待裁决事项见 items。',
                '没有对应登记的，删除该引用或先登记待裁决事项。']),
    'GOV-02': ('ARCHITECT_DECISION', '把未批准的历史提案当作依据', True, '架构负责人',
               ['删除对历史提案的引用，历史结论只保存在 decision_register.historical_proposals。',
                '需要它的结论时，按其 maps_to 找到对应的 LD 事项，等待或申请裁决。']),
    'GOV-03': ('AI_FIXABLE', '引用了已否决、已取代或已撤回的裁决', True, None,
               ['改为引用取代它的裁决，或删除该依据。']),
    'GOV-04': ('BUSINESS_DECISION', '待裁决分支被登记为已完成', False, '见裁决的 decider_role',
               ['把该阶段改回未完成的状态（例如 PARTIAL_ 或 AWAIT_ 开头），不要选择业务行为。',
                '确实只完成了不受影响的分支时，在 admission.decision_exclusions 写明未做的分支，并请架构负责人评审。',
                '裁决后由 decider_role 写入 resolution，再实现并验证该分支。']),
    'GOV-05': ('BUSINESS_DECISION', '待裁决事项被声明为已裁决', False, '见裁决的 decider_role',
               ['删除“已裁决/已批准”的说法；裁决结论只能由 decider_role 写入 resolution。']),
    'GOV-06': ('ARCHITECT_DECISION', '批准记录不完整或不可信', False, '架构负责人',
               ['批准须有 record（仓库内存在的文件）、approved_on、baseline 和 approver_role，批准人不能是 AI 或工具。',
                '不要补造批准信息；没有真实批准时把 outcome 改回提案或删除 resolution。']),
    'GOV-07': ('ARCHITECT_DECISION', '同一行为存在相互冲突的有效裁决', False, '架构负责人',
               ['由架构负责人决定保留哪一项，并在另一项写明 supersedes 或改为 SUPERSEDED。']),
    'GOV-08': ('ARCHITECT_DECISION', '历史提案被标记为批准或导入正式清单', False, '架构负责人',
               ['历史提案的 approval 只能是 NOT_APPROVED，不能出现在 formal_decisions 或批准差异清单中。',
                '确需采用的结论，按新事项登记并走裁决流程。']),
    'GOV-09': ('ARCHITECT_DECISION', '正式裁决索引与批准原文不一致', False, '架构负责人',
               ['formal_decisions 的 source 必须指向写有该编号的原文，批准差异清单只能含已批准的编号。']),
    'GOV-10': ('ARCHITECT_DECISION', '批准范围不覆盖当前任务或行为', False, '架构负责人',
               ['改为申请该任务的裁决，或请架构负责人扩大 scope_tasks；AI 不能自行扩大。']),
    'GOV-11': ('AI_FIXABLE', '裁决登记字段不一致', True, None,
               ['按 governance 的定义补全 blocked_stages、tasks 等字段，排除说明只能指向本任务未裁决的事项。']),
    'GOV-12': ('ARCHITECT_DECISION', '生产代码引用了未批准的裁决', True, '架构负责人',
               ['删除该注释或实现依据；业务行为只能依据已批准裁决或 Legacy 已定义行为。']),
    'AUTH-01': ('HUMAN_DECISION', '新增或修改了批准记录', False, '架构负责人与业务负责人',
                ['待审提交里的批准只是提案，合入前由具名人员评审并在评审记录中确认。',
                 '实现代码不要和批准记录放在同一个提交里依赖它。']),
    'AUTH-02': ('ARCHITECT_DECISION', '历史提案的批准状态被修改', False, '架构负责人',
                ['恢复为 NOT_APPROVED；采用其结论须按新事项登记。']),
    'AUTH-03': ('ARCHITECT_DECISION', '裁决登记被删除、改弱或改变阻塞范围', False, '架构负责人',
                ['恢复原登记，或由架构负责人在评审中确认改动。']),
    'AUTH-04': ('MAINTAINER_REVIEW', '任务授权范围或验收标准被修改', False, '架构负责人',
                ['permitted_scope、forbidden、behavior_contracts、acceptance_assertions 只能经评审修改。',
                 '实现需要越过范围时，停止并提交范围变更申请。']),
    'AUTH-05': ('MAINTAINER_REVIEW', '受保护的规则、门禁或 Oracle 文件被修改', False, '见 protected_paths',
                ['说明修改理由和影响面，由登记的角色评审；不要用修改门禁让检查通过。']),
    'AUTH-06': ('MAINTAINER_REVIEW', '治理规则或检查器本身被修改', False, '测试工程维护人',
                ['本次检查使用的是候选版本的规则，结论不可信。由可信环境用基线版本复跑，并由维护人评审。']),
    'AUTH-07': ('HUMAN_DECISION', '没有可信基线，无法判断授权变化', False, '测试工程维护人',
                ['用 --base <可信提交> 指定基线，或先 git fetch 取得 origin/main。']),
}
NEXT_STEP = {
    'AI_FIXABLE': 'AI 可以自行修正数据后重跑',
    'EVIDENCE_REQUIRED': '补充执行证据后重跑',
    'MAINTAINER_REVIEW': '需要维护人确认',
    'ARCHITECT_DECISION': '需要架构负责人处理',
    'BUSINESS_DECISION': '需要裁决人决定，AI 只能撤回声明和继续取证',
    'HUMAN_DECISION': '需要具名人员评审或裁决',
    'PRODUCT_ENVIRONMENT': '需要产品或真机环境',
}
RERUN = {
    'consistency': 'python3 -B telephony_core_service/services/multisim/test/scripts/task_board.py --check-decisions',
    'changes': 'python3 -B telephony_core_service/services/multisim/test/scripts/task_board.py --check-changes '
               '--base <可信提交>',
}


def finding(rule, message, severity='violation', **fields):
    """Builds one structured finding; severity violation gives exit 1, review gives exit 2."""
    category, title, fixable, role, steps = RULES[rule]
    row = {'rule': rule, 'category': category, 'title': title, 'message': message, 'severity': severity,
           'task': None, 'decision': None, 'file': TASKS_PATH, 'field': None, 'current': None, 'expected': None,
           'basis': None, 'ai_may_fix': fixable, 'human_role': role, 'steps': steps,
           'next': NEXT_STEP[category], 'rerun': RERUN['changes' if rule.startswith('AUTH') else 'consistency']}
    row.update({key: value for key, value in fields.items() if value is not None})
    return row


def normalize(ident):
    """Writes CD05 as CD-05 so that compact stage values and prose name the same decision."""
    return re.sub(r'^CD(\d)', r'CD-\1', ident)


def decision_state(entry):
    """Derives the approval state of one register item; implementation and verification live elsewhere."""
    resolution = entry.get('resolution') or {}
    outcome = resolution.get('outcome')
    if outcome:
        return outcome
    return {'NEEDS_TEST': 'EVIDENCE_NEEDED', 'DECISION_REQUIRED': 'AWAITING_DECISION',
            'PRESERVE_LEGACY': 'PRESERVE_LEGACY', 'TARGET_CONTRACT': 'COVERED'}.get(entry.get('handling'), 'UNKNOWN')


def catalogue(data):
    """Returns every decision number the ledger knows, with its kind and approval state."""
    register = data['decision_register']
    known = {key: ('formal', row.get('status', 'APPROVED'), row)
             for key, row in register.get('formal_decisions', {}).items()}
    known.update({key: ('item', decision_state(row), row) for key, row in register['items'].items()})
    known.update({key: ('historical', row.get('approval', 'NOT_APPROVED'), row)
                  for key, row in register.get('historical_proposals', {}).items() if not key.startswith('_')})
    return known


def approvals(data):
    """Returns the approval content of every effective decision, so two ledgers can be compared."""
    register = data['decision_register']
    found = {key: json.dumps(row, ensure_ascii=False, sort_keys=True)
             for key, row in register.get('formal_decisions', {}).items() if row.get('status') == 'APPROVED'}
    found.update({key: json.dumps(row['resolution'], ensure_ascii=False, sort_keys=True)
                  for key, row in register['items'].items()
                  if (row.get('resolution') or {}).get('outcome') == 'APPROVED'})
    return found


def effective_approvals(data, trusted=None):
    """
    Returns the decisions that may support an implementation.

    Without a trusted ledger every complete approval counts; with one, only approvals that the trusted ledger
    already contains unchanged count, so an approval written by the change under review has no effect.
    """
    current = approvals(data)
    keys = {key for key in current if not approval_problems(key, data)}
    if trusted is not None:
        before = approvals(trusted)
        keys = {key for key in keys if before.get(key) == current[key]}
    return keys


def approval_problems(key, data):
    """Lists what is missing from the approval record of one register resolution."""
    row = data['decision_register']['items'].get(key)
    if not row:
        return []
    approval = (row.get('resolution') or {}).get('approval') or {}
    missing = [field for field in ('record', 'approved_on', 'baseline', 'approver_role') if not approval.get(field)]
    problems = [f'approval lacks {", ".join(missing)}'] if missing else []
    record = approval.get('record')
    if record and not (CORE / record).is_file() and not (REPO / record).is_file():
        problems.append(f'approval record {record} does not exist')
    if MACHINE_APPROVER.search(str(approval.get('approver_role') or '')):
        problems.append(f"approver {approval['approver_role']} is not a person or role")
    return problems


def pending_items(data, task_id=None):
    """Yields (id, item) of register items that still wait for evidence or a ruling."""
    for key, row in data['decision_register']['items'].items():
        applies = task_id is None or task_id in row['tasks']
        if row.get('handling') in PENDING and not row.get('resolution') and applies:
            yield key, row


def task_references(data):
    """Yields (task, field path, decision number) for every decision cited by tasks and behavior facts."""
    for key, task in data['tasks'].items():
        for name in TASK_TEXT_FIELDS:
            value = task.get(name)
            if value is None:
                continue
            items = value.items() if isinstance(value, dict) else [('', value)]
            for sub, text in items:
                for match in DECISION_ID.finditer(json.dumps(text, ensure_ascii=False)):
                    yield key, f'tasks.{key}.{name}' + (f'.{sub}' if sub else ''), normalize(match.group(1))
    for key, fact in data['behavior_facts'].items():
        for row in fact.get('compatibility_evidence', []):
            for name in ('approved_decision', 'open_decision'):
                if row.get(name):
                    yield row['task_id'], f'behavior_facts.{key}.compatibility_evidence.{row["behavior_id"]}.{name}', \
                        normalize(row[name])


def production_references(root=PRODUCTION):
    """Yields (path, line, decision number) cited by Target production sources."""
    for path in sorted(root.rglob('*')):
        if path.suffix not in ('.cpp', '.h', '.gn', '.gni') or 'test' in path.relative_to(root).parts[:1]:
            continue
        for number, line in enumerate(path.read_text(encoding='utf-8', errors='replace').splitlines(), 1):
            for match in DECISION_ID.finditer(line):
                yield path.relative_to(REPO).as_posix(), number, normalize(match.group(1))


def completed(value):
    """Returns whether a stage value claims finished work."""
    return bool(value) and not str(value).startswith(NOT_DONE)


def consistency(data, sources=True):
    """Returns every contradiction between decisions, approvals and task states of one ledger."""
    known, found = catalogue(data), []
    register = data['decision_register']
    tasks = data['tasks']
    for task, field, ident in task_references(data):
        kind, state, _ = known.get(ident, (None, None, None))
        if kind is None:
            found.append(finding('GOV-01', f'{field} cites {ident}, which is not registered', task=task,
                                 decision=ident, field=field, current=ident, expected='已登记的裁决编号'))
        elif kind == 'historical':
            found.append(finding('GOV-02', f'{field} cites the unapproved historical proposal {ident}', task=task,
                                 decision=ident, field=field, current=state, expected='APPROVED',
                                 basis='decision_register.historical_proposals.' + ident))
        elif state in CLOSED:
            found.append(finding('GOV-03', f'{field} cites {ident}, which is {state}', task=task, decision=ident,
                                 field=field, current=state, expected='有效裁决'))
    for key, row in pending_items(data):
        for task_id in row['tasks']:
            task = tasks.get(task_id)
            if not task:
                continue
            stages = task.get('stage_status') or {}
            excluded = ((task.get('admission') or {}).get('decision_exclusions') or {})
            for stage in row.get('blocked_stages', DEFAULT_STAGES):
                value = stages.get(stage)
                if stage in ('T3', 'T4') and completed(value) and key not in excluded:
                    found.append(finding(
                        'GOV-04', f'{task_id} records {stage} as {value} while {key} is undecided',
                        task=task_id, decision=key, field=f'tasks.{task_id}.stage_status.{stage}', current=value,
                        expected=f'未完成，或在 admission.decision_exclusions 写明不含 {key} 的分支',
                        basis=f'decision_register.items.{key}: {row["handling"]}，阻塞 {row["blocks"]}',
                        human_role=row['decider_role']))
            for stage, value in stages.items():
                if CLAIMS_DECISION.search(str(value)) and key in {normalize(m.group(1)) for m in
                                                                   DECISION_ID.finditer(str(value))}:
                    found.append(finding('GOV-05', f'{task_id}.{stage} says {key} is decided', task=task_id,
                                         decision=key, field=f'tasks.{task_id}.stage_status.{stage}', current=value,
                                         expected='裁决前不得声明已裁决', human_role=row['decider_role']))
    for task_id, task in tasks.items():
        for key in ((task.get('admission') or {}).get('decision_exclusions') or {}):
            row = register['items'].get(key)
            undecided = row and decision_state(row) in ('AWAITING_DECISION', 'EVIDENCE_NEEDED')
            if not undecided or task_id not in row['tasks']:
                found.append(finding('GOV-11', f'{task_id} excludes {key}, which is not an undecided item of the task',
                                     task=task_id, decision=key,
                                     field=f'tasks.{task_id}.admission.decision_exclusions'))
    for key, row in register['items'].items():
        stages = row.get('blocked_stages', DEFAULT_STAGES)
        if not isinstance(stages, list) or not set(stages) <= {'T2', 'T3', 'T4', 'PRODUCT'}:
            found.append(finding('GOV-11', f'{key} needs blocked_stages from T2, T3, T4 and PRODUCT', decision=key,
                                 field=f'decision_register.items.{key}.blocked_stages', current=stages))
        resolution = row.get('resolution')
        if resolution:
            if resolution.get('outcome') == 'APPROVED':
                found += [finding('GOV-06', f'{key}: {text}', decision=key,
                                  field=f'decision_register.items.{key}.resolution.approval')
                          for text in approval_problems(key, data)]
                extra = set(resolution.get('tasks') or row['tasks']) - set(row['tasks'])
                if extra:
                    found.append(finding('GOV-10', f'{key} approves tasks {sorted(extra)} that the item does not name',
                                         decision=key, field=f'decision_register.items.{key}.resolution.tasks'))
            elif resolution.get('outcome') not in CLOSED:
                found.append(finding('GOV-11', f"{key}: resolution outcome {resolution.get('outcome')} is undefined",
                                     decision=key, field=f'decision_register.items.{key}.resolution.outcome'))
    found += conflict_problems(data)
    found += historical_problems(data)
    found += formal_problems(data)
    found += scope_problems(data, known)
    if sources:
        for path, line, ident in production_references():
            kind, state, _ = known.get(ident, (None, None, None))
            if kind is None or kind == 'historical' or state not in ('APPROVED', 'PRESERVE_LEGACY', 'COVERED'):
                found.append(finding('GOV-12', f'{path}:{line} cites {ident} ({state or "unregistered"})',
                                     decision=ident, file=path, field=f'line {line}', current=state))
    return found


def conflict_problems(data):
    """Rejects two effective decisions on the same behavior unless one supersedes the other."""
    owners, found = {}, []
    register = data['decision_register']
    rows = [(key, row.get('behavior_scope') or [], []) for key, row in register.get('formal_decisions', {}).items()
            if row.get('status') == 'APPROVED']
    rows += [(key, row['resolution'].get('behavior_scope') or [], row['resolution'].get('supersedes') or [])
             for key, row in register['items'].items() if (row.get('resolution') or {}).get('outcome') == 'APPROVED']
    superseded = {old for _, _, olds in rows for old in olds}
    for key, scope, _ in rows:
        if key in superseded:
            continue
        for behavior in scope:
            other = owners.setdefault(behavior, key)
            if other != key:
                found.append(finding('GOV-07', f'{other} and {key} both decide {behavior}', decision=key,
                                     field='behavior_scope', current=[other, key], expected='只有一项有效'))
    return found


def historical_problems(data):
    """Keeps branch proposals out of every approved list."""
    register, found = data['decision_register'], []
    formal = set(register.get('formal_decisions', {}))
    for key, row in register.get('historical_proposals', {}).items():
        if key.startswith('_'):
            continue
        if row.get('approval') != 'NOT_APPROVED':
            found.append(finding('GOV-08', f'historical proposal {key} is marked {row.get("approval")}', decision=key,
                                 field=f'decision_register.historical_proposals.{key}.approval',
                                 current=row.get('approval'), expected='NOT_APPROVED'))
        if key in formal or key in register['items']:
            found.append(finding('GOV-08', f'historical proposal {key} is also registered as a decision', decision=key,
                                 field='decision_register'))
    return found


def formal_problems(data, contracts=None):
    """Checks that the formal index points at its record and that the approved-difference list holds only approvals."""
    register, found = data['decision_register'], []
    formal = register.get('formal_decisions', {})
    for key, row in formal.items():
        path = (row.get('source') or '').split('#', 1)[0]
        text = (CORE / path).read_text(encoding='utf-8') if path and (CORE / path).is_file() else ''
        if key not in text:
            found.append(finding('GOV-09', f'{key}: source {row.get("source")} does not record it', decision=key,
                                 field=f'decision_register.formal_decisions.{key}.source'))
    path = CORE / 'services/multisim/test/config/approved_compatibility_contracts.json'
    contracts = contracts if contracts is not None else json.loads(path.read_text())['contracts']
    for key, row in contracts.items():
        if row.get('status') == 'APPROVED_TARGET_BEHAVIOR' and formal.get(key, {}).get('status') != 'APPROVED':
            found.append(finding('GOV-08' if key in register.get('historical_proposals', {}) else 'GOV-09',
                                 f'approved_compatibility_contracts.json lists {key}, which is not a formal approval',
                                 decision=key, file=path.relative_to(REPO).as_posix(), field=f'contracts.{key}'))
    return found


def scope_problems(data, known):
    """Rejects an approved difference used by a task outside the approval's scope."""
    found = []
    for fact in data['behavior_facts'].values():
        for row in fact.get('compatibility_evidence', []):
            key = row.get('approved_decision')
            if not key or known.get(key, ('',))[0] != 'formal':
                continue
            scope = known[key][2].get('scope_tasks') or []
            if 'ALL' not in scope and row['task_id'] not in scope:
                found.append(finding('GOV-10', f"{row['behavior_id']} uses {key} outside its scope {scope}",
                                     task=row['task_id'], decision=key,
                                     field=f"compatibility_evidence.{row['behavior_id']}.approved_decision"))
    return found


def git(*args):
    return subprocess.run(['git', '-C', str(REPO), *args], capture_output=True, text=True)


def trusted_base(requested=None):
    """
    Returns the trusted base commit, or None when none can be established.

    Without --base the merge base with origin/main is used; when HEAD is already delivered there, the base is HEAD
    itself and only uncommitted changes are under review.
    """
    if requested:
        found = git('rev-parse', '--verify', '--quiet', requested + '^{commit}')
        return found.stdout.strip() or None
    found = git('merge-base', 'HEAD', 'origin/main')
    return found.stdout.strip() or None


def load_at(commit, path=TASKS_PATH):
    """Reads a JSON file of a commit, or None when the commit does not contain it."""
    shown = git('show', f'{commit}:{path}')
    return json.loads(shown.stdout) if shown.returncode == 0 else None


def changed_files(base):
    """Lists files that differ between the base and the working tree, including untracked ones."""
    tracked = git('diff', '--name-only', base).stdout.split()
    untracked = git('ls-files', '--others', '--exclude-standard').stdout.split()
    return sorted(set(tracked) | set(untracked))


def changes(base_data, data, files, policy_trusted=True):
    """Classifies authority-relevant differences between a trusted ledger and the candidate."""
    found = []
    governance = (base_data or {}).get('decision_register', {}).get('governance') or \
        data['decision_register'].get('governance', {})
    if not policy_trusted:
        found.append(finding('AUTH-06', 'the trusted base has no governance policy; the candidate policy was used',
                             severity='review'))
    for path in files:
        for rule in governance.get('protected_paths', []):
            if any(fnmatch.fnmatch(path, pattern) for pattern in rule['paths']):
                own = path.endswith(('decision_governance.py', 'task_board.py', 'behavior_evidence.py'))
                found.append(finding('AUTH-06' if own else 'AUTH-05', f"{path}: {rule['kind']}", severity='review',
                                     file=path, human_role=rule['role'], basis=f"protected_paths: {rule['authority']}"))
                break
    if base_data is None:
        return found
    before, after = approvals(base_data), approvals(data)
    for key in sorted(set(before) | set(after)):
        if before.get(key) != after.get(key):
            state = 'added' if key not in before else 'removed' if key not in after else 'changed'
            found.append(finding('AUTH-01', f'approval of {key} {state}', severity='review', decision=key,
                                 field='decision_register', current=state, expected='可信基线中的批准记录'))
    old_reg, new_reg = base_data['decision_register'], data['decision_register']
    for key, row in old_reg.get('formal_decisions', {}).items():
        new = new_reg.get('formal_decisions', {}).get(key)
        if new and set(new.get('scope_tasks') or []) - set(row.get('scope_tasks') or []):
            found.append(finding('AUTH-01', f'scope of {key} was extended', severity='review', decision=key,
                                 field=f'decision_register.formal_decisions.{key}.scope_tasks'))
    for key, row in new_reg.get('historical_proposals', {}).items():
        if key.startswith('_'):
            continue
        old = old_reg.get('historical_proposals', {}).get(key, {})
        if row.get('approval') != 'NOT_APPROVED' and row.get('approval') != old.get('approval'):
            found.append(finding('AUTH-02', f'historical proposal {key} changed to {row.get("approval")}', decision=key,
                                 field=f'decision_register.historical_proposals.{key}.approval'))
    for key, row in new_reg['items'].items():
        if key not in old_reg['items'] and row.get('handling') == 'TARGET_CONTRACT':
            found.append(finding('AUTH-03', f'new item {key} claims an existing Target contract covers it',
                                 severity='review', decision=key, field=f'decision_register.items.{key}.handling'))
    for key, row in old_reg['items'].items():
        new = new_reg['items'].get(key)
        if not new:
            found.append(finding('AUTH-03', f'{key} was removed', severity='review', decision=key))
            continue
        weaker = [name for name in ('handling', 'blocks', 'decider_role', 'question') if new.get(name) != row.get(name)]
        if set(row.get('tasks', [])) - set(new.get('tasks', [])):
            weaker.append('tasks')
        # An item without the field blocks T3 and T4, as in every other rule.
        if set(row.get('blocked_stages', DEFAULT_STAGES)) - set(new.get('blocked_stages', DEFAULT_STAGES)):
            weaker.append('blocked_stages')
        if weaker:
            found.append(finding('AUTH-03', f'{key} changed {", ".join(weaker)}', severity='review', decision=key,
                                 field=f'decision_register.items.{key}'))
    for key, task in data['tasks'].items():
        old = base_data['tasks'].get(key)
        if not old:
            continue
        for name in TASK_PROTECTED:
            if name == 'permitted_scope':
                grown = set(task.get(name) or []) - set(old.get(name) or [])
                if grown:
                    found.append(finding('AUTH-04', f'{key}: permitted_scope gained {sorted(grown)}', severity='review',
                                         task=key, field=f'tasks.{key}.permitted_scope', current=sorted(grown)))
            elif json.dumps(task.get(name), ensure_ascii=False) != json.dumps(old.get(name), ensure_ascii=False):
                found.append(finding('AUTH-04', f'{key}: {name} changed', severity='review', task=key,
                                     field=f'tasks.{key}.{name}'))
        new_ex = (task.get('admission') or {}).get('decision_exclusions') or {}
        old_ex = (old.get('admission') or {}).get('decision_exclusions') or {}
        for decision in sorted(set(new_ex) - set(old_ex)):
            found.append(finding('AUTH-04', f'{key}: a completion claim now excludes {decision}', severity='review',
                                 task=key, decision=decision, field=f'tasks.{key}.admission.decision_exclusions',
                                 human_role='架构负责人'))
    return found


def check_changes(requested=None):
    """Runs the change check against a trusted base and returns (exit code, base, findings)."""
    base = trusted_base(requested)
    if not base:
        return 2, None, [finding('AUTH-07', 'no trusted base commit is available', severity='review')]
    files = changed_files(base)
    current = json.loads(TASKS.read_text(encoding='utf-8'))
    base_data = load_at(base)
    trusted_policy = bool(base_data and base_data['decision_register'].get('governance'))
    found = changes(base_data, current, files, policy_trusted=trusted_policy)
    found += [row for row in consistency(current) if row['severity'] == 'violation']
    return exit_code(found), base, found


def admission(task_id, data, trusted=None):
    """Returns (violations, open items) that the decision register adds to the delivery check of one task."""
    violations = [row for row in consistency(data, sources=False) if row.get('task') == task_id]
    open_items = []
    excluded = ((data['tasks'][task_id].get('admission') or {}).get('decision_exclusions') or {})
    for key, row in pending_items(data, task_id):
        if set(row.get('blocked_stages', DEFAULT_STAGES)) & {'T3', 'T4'}:
            note = '（已排除该分支，排除说明须经评审）' if key in excluded else ''
            open_items.append(f"{key} {row['title']}：{decision_state(row)}，阻塞 {row['blocks']}，"
                              f"等{row['decider_role']}{note}")
    if trusted is not None:
        register = data['decision_register']
        scope = {key: row.get('scope_tasks', []) for key, row in register.get('formal_decisions', {}).items()}
        scope.update({key: (row.get('resolution') or {}).get('tasks') or row.get('tasks', [])
                      for key, row in register['items'].items()})
        unverified = set(approvals(data)) - effective_approvals(data, trusted)
        open_items += [f'{key}: 批准记录不在可信基线中，尚未生效' for key in sorted(unverified)
                       if task_id in scope[key] or 'ALL' in scope[key]]
    return violations, open_items


def exit_code(found):
    """Maps findings to the shared exit codes."""
    if any(row['severity'] == 'violation' for row in found):
        return 1
    return 2 if found else 0


def render(found, header):
    """Formats findings for a developer: problem, place, current and expected state, who decides and what to do."""
    lines = [header]
    for row in found:
        lines.append(f"[{row['rule']}] {row['title']}：{row['message']}")
        place = ' '.join(text for text in (f"任务 {row['task']}" if row['task'] else '',
                                           f"裁决 {row['decision']}" if row['decision'] else '') if text)
        if place:
            lines.append(f'  {place}')
        lines.append(f"  位置：{row['file']}" + (f" {row['field']}" if row['field'] else ''))
        if row['current'] is not None or row['expected'] is not None:
            lines.append(f"  当前：{row['current']}；期望：{row['expected']}")
        if row['basis']:
            lines.append(f"  依据：{row['basis']}")
        lines.append(f"  处理：{row['next']}；AI {'可以' if row['ai_may_fix'] else '不能'}自行修正"
                     + (f"；人工角色：{row['human_role']}" if row['human_role'] else ''))
        lines += [f'    {index}. {step}' for index, step in enumerate(row['steps'], 1)]
        lines.append(f"  重新验证：{row['rerun']}")
    return '\n'.join(lines)


def report(command, found, **extra):
    """Returns the machine-readable result that CI and AI tools consume."""
    code = exit_code(found)
    return {'format': FORMAT, 'command': command, 'status': ['PASS', 'FAIL', 'NEEDS_HUMAN'][code], 'exit_code': code,
            **extra, 'findings': found}


def decision_card(ident, data):
    """Renders one decision with its state, blocked scope, options and the actions allowed while it is open."""
    ident = normalize(ident)
    known = catalogue(data)
    if ident not in known:
        return None
    kind, state, row = known[ident]
    governance = data['decision_register'].get('governance', {})
    kinds = {'formal': '正式批准', 'item': '登记事项', 'historical': '历史提案（未批准）'}
    lines = [f"{ident} {row.get('title', '')}", f'类别：{kinds[kind]}；状态：{state}']
    if kind == 'formal':
        approval = row.get('approval') or {}
        tasks = '全部任务' if 'ALL' in row['scope_tasks'] else '、'.join(row['scope_tasks'])
        lines += [f"原文：{row['source']}", f'适用任务：{tasks}',
                  f"批准信息：日期 {approval.get('approved_on') or '原记录未写'}，基线 {approval.get('baseline') or '原记录未写'}，"
                  f"批准人 {approval.get('approver_role') or '原记录未写'}"]
        return '\n'.join(lines)
    if kind == 'historical':
        lines.append(f"处置：{row['disposition']}。{row['recommendation']}")
        lines += [f"  - {item['behavior']}：{item['category']}，对应 {'、'.join(item['maps_to']) or '无'}，阻塞 {item['blocks']}"
                  for item in row['behaviors']]
        lines.append('不能作为任何实现或兼容声明的依据。')
        return '\n'.join(lines)
    lines += [f"任务：{'、'.join(row['tasks']) or '无'}", f"问题：{row['finding']}", f"待决：{row['question']}",
              f"阻塞：{row['blocks']}（阶段 {'、'.join(row.get('blocked_stages', [])) or '无'}）",
              f"裁决人：{row['decider_role']}", f"建议：{row['recommendation']}"]
    for name, title in (('evidence', '证据'), ('target_status', 'Target 现状')):
        value = row.get(name)
        if value:
            lines += [f'{title}：'] + ([f'  - {text}' for text in value] if isinstance(value, list) else [f'  {value}'])
    if row.get('options'):
        lines += ['可选方案：'] + [f'  {key}. {text}' for key, text in row['options'].items()]
    if state in ('AWAITING_DECISION', 'EVIDENCE_NEEDED'):
        lines += ['裁决前允许：'] + [f'  - {text}' for text in governance.get('allowed_while_pending', [])]
        lines += ['裁决前禁止：'] + [f'  - {text}' for text in governance.get('forbidden_while_pending', [])]
    related = [key for key, item in data['decision_register'].get('historical_proposals', {}).items()
               if not key.startswith('_') and any(ident in entry['maps_to'] for entry in item['behaviors'])]
    if related:
        lines.append(f"相关历史提案（未批准）：{'、'.join(related)}")
    return '\n'.join(lines)
