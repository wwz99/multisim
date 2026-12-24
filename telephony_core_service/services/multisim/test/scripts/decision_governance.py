#!/usr/bin/env python3
"""
Keeps architecture decisions, their approvals and the AI authority boundary consistent with the task ledger.

The rules read the decision register of docs/SIM_Migration_Tasks.json. Approval is a human act: this module can only
recognise an approval that already exists in a trusted base commit. Everything added by the change under review is a
proposal until a named person accepts it through review. The trusted base may let any AI session, including the
writer, review some changes instead (governance.ai_review). Such a record can only confirm that nothing was relaxed.

consistency   contradictions inside one ledger (part of task_board.py --check and of the integrity gate)
changes       authority-relevant changes of a candidate against a trusted base (task_board.py --check-changes)
admission     decision items that keep one task from delivery (used by behavior_evidence.py admit)

The change check runs the checker of the trusted base, not the candidate's copy, so a change cannot approve itself by
editing this file. A CI job runs the same entry directly from the base:

    BASE=$(git merge-base HEAD origin/<target branch>)
    git show $BASE:telephony_core_service/services/multisim/test/scripts/decision_governance.py > /tmp/gov.py
    SIM_GOVERNANCE_REPO=<checkout> SIM_GOVERNANCE_TRUSTED_BASE=$BASE python3 -I /tmp/gov.py check-changes --json

Without SIM_GOVERNANCE_TRUSTED_BASE the base is the merge base of HEAD and origin/main; --base may only repeat it.

Exit codes of the commands built on it: 0 satisfied, 1 a rule is violated, 2 a person or more evidence is needed.
"""
import argparse
import copy
import datetime
import fnmatch
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import unicodedata
from pathlib import Path

if os.environ.get('SIM_GOVERNANCE_REPO'):
    # Started from a copy outside the checkout: the checkout is named explicitly.
    REPO = Path(os.environ['SIM_GOVERNANCE_REPO']).resolve()
    CORE = REPO / 'telephony_core_service'
else:
    from _paths import CORE, REPO

FORMAT = 'decision_governance/1'
TASKS = CORE / 'docs/SIM_Migration_Tasks.json'
TASKS_PATH = TASKS.relative_to(REPO).as_posix()
# Structural ledger changes are checked by task_changes; generated views are checked against their inputs.
GENERATED_OR_FIELD_CHECKED = {
    TASKS_PATH, 'telephony_core_service/docs/SIM_Claimable_Tasks.md',
    'telephony_core_service/services/multisim/test/docs/Test_Flow_Traceability.md',
    'telephony_core_service/services/multisim/test/docs/test_flow_catalog.json',
}
CHECKER_PATH = 'telephony_core_service/services/multisim/test/scripts/decision_governance.py'
CONTRACTS = 'services/multisim/test/config/approved_compatibility_contracts.json'
PRODUCTION = CORE / 'services/multisim'
PRODUCTION_SUFFIXES = ('.c', '.cc', '.cpp', '.h', '.hpp', '.gn', '.gni', '.json')
# Dashes that people and tools write in place of a hyphen.
DASHES = '\u2010\u2011\u2012\u2013\u2014\u2212\ufe63\uff0d'
# Decision numbers after canonical_text: CD-05, CD05, CD_05, CD 5 and CD-ROLE-1 all name a decision.
DECISION_ID = re.compile(r'(?<![A-Z0-9])(CD[-_ ]?ROLE[-_ ]?\d{1,2}|CD[-_ ]?\d{1,3}|AE[-_ ]?\d{1,2}|LD[-_ ]?\d{1,3})'
                         r'(?![0-9A-Z])')
# A stage value that starts with one of these words claims no completed work, unless it also says it is done.
NOT_DONE = ('AWAIT', 'NOT_STARTED', 'NOT_RUN', 'PARTIAL', 'READY_FOR', 'BLOCKED', 'SOURCE_AUDIT', 'BASELINE_CAPTURED',
            'IN_PROGRESS', 'PLANNED', 'PENDING', 'DRAFT', 'TODO', 'WIP')
DONE_WORDS = re.compile(r'(?<![A-Z])(?:DONE|PASS|PASSED|VERIFIED|COMPLETE|COMPLETED|IMPLEMENTED|ACCEPTED|FIXED)'
                        r'(?![A-Z])|已实现|已完成|实现完成|全部通过|已通过|已验证|已交付')
# DECIDED or APPROVED as a word or a token of a compact value, but not UNDECIDED, NOT_APPROVED or 未批准.
CLAIMS_DECISION = re.compile(r'(?<![A-Z])(?<!NOT_)(?<!NOT )(?:DECIDED|APPROVED)(?![A-Z])|'
                             r'(?<!不是)(?<!未)(?<!非)(?<!尚未)已(?:裁决|批准)|裁决通过|批准通过|(?<!未)(?<!不)获批|'
                             r'(?<!未)(?<!不)已同意|(?:负责人|口头|书面|评审)同意|同意(?:采用|按|实施)|评审确认|确认采用')
PENDING = {'DECISION_REQUIRED', 'NEEDS_TEST'}
CLOSED = {'REJECTED', 'SUPERSEDED', 'WITHDRAWN'}
OUTCOMES = {'APPROVED'} | CLOSED
# The approver of a real decision is a person or a role, never the tool that wrote the change.
MACHINE_APPROVER = re.compile(r'(?<![A-Z])(?:AI|CLAUDE|GPT|CHATGPT|COPILOT|CODEX|GEMINI|LLM|BOT|AUTO\w*|AGENT)'
                              r'(?![A-Z])|OPENAI|ANTHROPIC|A\.I\.|自动|机器人|模型|助手|人工智能')
CLAIM_FIELDS = ('stage_status', 'claim_notes', 'admission')
# Fields of a register item that record evidence or a proposal; changing them needs no reviewer.
FREE_ITEM_FIELDS = {'evidence', 'options', 'recommendation', 'target_status', 'finding', 'legacy_anchors', 'facts'}
# Task fields that grant authority or define acceptance.
TASK_PROTECTED = ('permitted_scope', 'forbidden', 'acceptance_assertions', 'behavior_contracts', 'depends_on')

# Rule catalogue: category, Chinese title, whether an AI may correct the data itself, human role, steps.
# Stages an undecided item blocks when its entry does not say otherwise.
DEFAULT_STAGES = ['T3', 'T4']
RULES = {
    'GOV-13': ('AI_FIXABLE', '自主决策记录或授权证据不完整', True, None,
               ['按有效规则登记风险、反例及回退，补实际验证报告。未验证时保持阶段未完成。']),
    'GOV-14': ('AI_FIXABLE', '共享测试追加不符合授权', True, None,
               ['核对 T2 领取、文件和用例。仅可追加独立测试，其他变更交维护人评审。']),
    'GOV-15': ('EVIDENCE_NEEDED', '阶段证据或提交顺序不完整', True, None,
               ['先提交 T2 刻画，再提交 T3 实现。T4 记录应由独立审查人提交，并指向实际复核的 T3 版本。']),
    'GOV-01': ('AI_FIXABLE', '引用了不存在的裁决编号', True, None,
               ['核对编号拼写；正式裁决见 decision_register.formal_decisions，待裁决事项见 items。',
                '没有对应登记的，删除该引用或先登记待裁决事项。']),
    'GOV-02': ('AI_FIXABLE', '把未批准的历史提案当作依据', True, None,
               ['删除对历史提案的引用，历史结论只保存在 decision_register.historical_proposals。',
                '需要它的结论时，用 task_board.py --decision <编号> 查看其对应的 LD 事项，等待或申请裁决；'
                '是否采用由该事项的裁决人决定。']),
    'GOV-03': ('AI_FIXABLE', '引用了已否决、已取代或已撤回的裁决', True, None,
               ['改为引用取代它的裁决，或删除该依据。']),
    'GOV-04': ('BUSINESS_DECISION', '待裁决分支被登记为已完成', False, '见裁决的 decider_role',
               ['把该阶段改回未完成的状态（例如 PARTIAL_ 或 AWAIT_ 开头），不要选择业务行为。',
                '确实只完成了不受影响的分支时，在 admission.decision_exclusions 写明未做的分支，并请架构负责人评审。',
                '裁决后由 decider_role 写入 resolution，再实现并验证该分支。']),
    'GOV-05': ('BUSINESS_DECISION', '待裁决事项被声明为已裁决', False, '见裁决的 decider_role',
               ['删除“已裁决/已批准”的说法；裁决结论只能由 decider_role 写入 resolution。']),
    'GOV-06': ('ARCHITECT_DECISION', '批准记录不完整或不可信', False, '架构负责人',
               ['批准须有 record（仓库内存在、且写有该编号的文件）、approved_on、baseline 和 approver_role，'
                'approver_role 不能是 AI、模型或工具。',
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
    'GOV-12': ('AI_FIXABLE', '生产代码引用了未批准的裁决', True, None,
               ['删除该注释或实现依据；业务行为只能依据已批准裁决或 Legacy 已定义行为。',
                '实现确实依赖该结论时，停下该分支，等对应事项裁决。']),
    'GOV-16': ('AI_FIXABLE', 'AI 复核记录不成立', True, None,
               ['按提示补证据，对已提交的版本重新自审，并追加一条新记录。',
                '证明不了没有放宽时，恢复可信基线中的内容。']),
    'AUTH-01': ('HUMAN_DECISION', '新增或修改了批准记录', False, '架构负责人与业务负责人',
                ['待审提交里的批准只是提案，合入前由具名人员评审并在评审记录中确认。',
                 '实现代码不要和批准记录放在同一个提交里依赖它。']),
    'AUTH-02': ('ARCHITECT_DECISION', '历史提案被新增、删除或修改', False, '架构负责人',
                ['历史提案只作取证，approval 只能是 NOT_APPROVED，删除或改写要说明理由并经架构负责人评审。',
                 '采用其结论须按新事项登记并走裁决流程。']),
    'AUTH-03': ('ARCHITECT_DECISION', '裁决登记被删除、改弱、改变阻塞范围或声明已有契约覆盖', False, '架构负责人',
                ['在提交说明中写明理由和依据（新增条目写明为什么不需要裁决），由架构负责人在评审中确认。',
                 '评审不认可时：改动恢复原登记；新增条目改为 DECISION_REQUIRED。']),
    'AUTH-04': ('ARCHITECT_DECISION', '任务授权范围或验收标准被修改', False, '架构负责人',
                ['permitted_scope、forbidden、behavior_contracts、acceptance_assertions 和 decision_exclusions '
                 '只能经评审修改。',
                 '实现需要越过范围时，停止并提交范围变更申请；排除说明须写明未完成的分支，由架构负责人确认。']),
    'AUTH-05': ('MAINTAINER_REVIEW', '受保护的规则、门禁、Oracle 或批准文件被修改', False, '见 protected_paths',
                ['说明修改理由和影响面，由登记的角色评审；不要用修改门禁让检查通过。']),
    'AUTH-06': ('MAINTAINER_REVIEW', '治理规则或检查器本身被修改', False, '测试工程维护人',
                ['治理规则和检查器以可信基线中的版本为准，候选版本的改动不能为本次提交放行。',
                 '由维护人评审改动本身；评审通过并合入后，它成为可信基线，这一项不再出现。']),
    'AUTH-07': ('MAINTAINER_REVIEW', '没有可信基线，无法判断授权变化', False, '测试工程维护人',
                ['用 --base <可信提交> 指定一个存在的提交，或先 git fetch 取得 origin/main。']),
}
# The same words classify the open items of behavior_evidence.py admit.
NEXT_STEP = {
    'AI_FIXABLE': 'AI 可以自行修正数据后重跑',
    'EVIDENCE_NEEDED': '补充证据或执行结果后重跑',
    'CLEAN_CHECKOUT': '提交或撤销工作区改动后重跑',
    'MAINTAINER_REVIEW': '需要维护人确认',
    'ARCHITECT_DECISION': '需要架构负责人处理',
    'BUSINESS_DECISION': '需要裁决人决定，AI 只能撤回声明和继续取证',
    'HUMAN_DECISION': '需要具名人员评审或裁决',
    'PRODUCT_DEVICE': '需要产品或真机环境',
}
# Commands are written for the telephony_core_service/ directory, like every command of the guide.
RERUN = {
    'consistency': 'python3 -B services/multisim/test/scripts/task_board.py --check-decisions',
    'changes': 'python3 -B services/multisim/test/scripts/task_board.py --check-changes --base <可信提交>',
}


def finding(rule, message, severity='violation', **fields):
    """Builds one structured finding; severity violation gives exit 1, review gives exit 2."""
    category, title, fixable, role, steps = RULES[rule]
    row = {'rule': rule, 'category': category, 'title': title, 'message': message, 'severity': severity,
           'task': None, 'decision': None, 'file': TASKS_PATH, 'field': None, 'current': None, 'expected': None,
           'basis': None, 'ai_may_fix': fixable, 'human_role': role, 'steps': steps,
           'next': NEXT_STEP[category],
           'rerun': RERUN['changes' if rule.startswith('AUTH') or rule == 'GOV-15' else 'consistency']}
    row.update({key: value for key, value in fields.items() if value is not None})
    row['next'] = NEXT_STEP[row['category']]
    return row


def canonical_text(text):
    """Folds full-width forms, dashes and case so that every spelling of a decision number is found."""
    text = unicodedata.normalize('NFKC', str(text)).upper()
    for dash in DASHES:
        text = text.replace(dash, '-')
    return text


def normalize(ident):
    """Writes CD05, cd-5 or CD_05 as CD-05, the spelling of the register."""
    ident = canonical_text(ident)
    role = re.fullmatch(r'CD[-_ ]?ROLE[-_ ]?(\d+)', ident)
    if role:
        return f'CD-ROLE-{int(role.group(1)):02d}'
    plain = re.fullmatch(r'(CD|AE|LD)[-_ ]?(\d+)', ident)
    return f'{plain.group(1)}-{int(plain.group(2)):02d}' if plain else ident


def cited(text):
    """Returns the decision numbers named in a text, in register spelling."""
    return {normalize(match.group(1)) for match in DECISION_ID.finditer(canonical_text(text))}


def claims_decision(text):
    """Returns whether a text says that something was decided or approved."""
    return bool(CLAIMS_DECISION.search(canonical_text(text)))


def resolution_of(row):
    """Returns the resolution of an item as a dictionary, or None when it has none or a malformed one."""
    value = row.get('resolution')
    return value if isinstance(value, dict) else None


def decision_state(entry):
    """Derives the approval state of one register item; implementation and verification live elsewhere."""
    resolution = resolution_of(entry)
    if resolution and resolution.get('outcome'):
        return resolution['outcome']
    if entry.get('resolution'):
        return 'MALFORMED'
    return {'NEEDS_TEST': 'EVIDENCE_NEEDED', 'DECISION_REQUIRED': 'AWAITING_DECISION',
            'PRESERVE_LEGACY': 'PRESERVE_LEGACY', 'TARGET_CONTRACT': 'COVERED'}.get(entry.get('handling'), 'UNKNOWN')


def catalogue(data):
    """Returns every decision number the ledger knows, with its kind and approval state."""
    register = data['decision_register']
    known = {key: ('formal', row.get('status'), row) for key, row in register.get('formal_decisions', {}).items()}
    known.update({key: ('item', decision_state(row), row) for key, row in register['items'].items()})
    known.update({key: ('historical', row.get('approval', 'NOT_APPROVED'), row)
                  for key, row in register.get('historical_proposals', {}).items() if not key.startswith('_')})
    return known


def approval_content(data):
    """Returns what every formal decision and every item resolution says, whatever its status, for comparison."""
    register = data['decision_register']
    found = {key: json.dumps(row, ensure_ascii=False, sort_keys=True)
             for key, row in register.get('formal_decisions', {}).items()}
    # The tasks of an item belong to its approval: an approval cannot reach a task it did not name.
    found.update({key: json.dumps({'resolution': row['resolution'], 'tasks': row.get('tasks')}, ensure_ascii=False,
                                  sort_keys=True)
                  for key, row in register['items'].items() if row.get('resolution') is not None})
    return found


def approved_keys(data):
    """Returns the decisions that the ledger itself records as approved."""
    register = data['decision_register']
    keys = {key for key, row in register.get('formal_decisions', {}).items() if row.get('status') == 'APPROVED'}
    return keys | {key for key, row in register['items'].items() if decision_state(row) == 'APPROVED'}


def effective_approvals(data, trusted=None):
    """
    Returns the decisions that may support an implementation.

    Without a trusted ledger every complete approval counts; with one, only approvals that the trusted ledger
    already contains unchanged count, so an approval written by the change under review has no effect.
    """
    keys = {key for key in approved_keys(data) if not approval_problems(key, data)}
    if trusted is not None:
        before, current = approval_content(trusted), approval_content(data)
        keys = {key for key in keys if key in approved_keys(trusted) and before.get(key) == current.get(key)}
    return keys


def read_record(record):
    """Reads an approval record named relative to the component or the repository, or returns None."""
    for root in (CORE, REPO):
        path = root / str(record).split('#', 1)[0]
        if path.is_file():
            return path.read_text(encoding='utf-8', errors='replace')
    return None


def approval_problems(key, data):
    """Lists what is missing or untrustworthy in the approval record of one register resolution."""
    row = data['decision_register']['items'].get(key)
    if not row:
        return []
    approval = (resolution_of(row) or {}).get('approval') or {}
    if not isinstance(approval, dict):
        return ['approval 不是对象']
    missing = [field for field in ('record', 'approved_on', 'baseline', 'approver_role') if not approval.get(field)]
    problems = [f'批准缺少 {", ".join(missing)}'] if missing else []
    record = approval.get('record')
    text = read_record(record) if record else None
    if record and text is None:
        problems.append(f'批准文件 {record} 不存在')
    elif text is not None and key not in cited(text):
        problems.append(f'批准文件 {record} 没有写到 {key}')
    if approval.get('approved_on') and not re.fullmatch(r'\d{4}-\d{2}-\d{2}', str(approval['approved_on'])):
        problems.append('approved_on 不是 YYYY-MM-DD')
    if approval.get('baseline') and not re.fullmatch(r'[0-9a-f]{7,40}', str(approval['baseline'])):
        problems.append('baseline 不是提交号')
    if MACHINE_APPROVER.search(canonical_text(approval.get('approver_role') or '')):
        problems.append(f"批准人 {approval['approver_role']} 不是人或岗位")
    return problems


def pending_items(data, task_id=None):
    """Yields (id, item) of register items that still wait for evidence or a ruling."""
    for key, row in data['decision_register']['items'].items():
        applies = task_id is None or task_id in (row.get('tasks') or [])
        if row.get('handling') in PENDING and row.get('resolution') is None and applies:
            yield key, row


def delegation(data):
    """The versioned rules live inside governance, never in the author's risk log."""
    policy = ((data or {}).get('decision_register', {}).get('governance') or {}).get('delegation')
    return policy if isinstance(policy, dict) else {}


def valid_checks(rule):
    if 'checks' not in rule:
        return True
    checks = rule['checks']
    return (rule.get('mode') == 'L2' and isinstance(checks, list) and bool(checks)
            and all(isinstance(c, str) and re.fullmatch('[a-z][a-z0-9-]*', c) for c in checks)
            and len(set(checks)) == len(checks))


def evidence_tags(data, key):
    """Names the observations required in the per-task verification report, not in a generic decision."""
    return [f'[{key}/{case}]' for case in route(data, key).get('checks', [])]


def route(data, key):
    """Manual decisions supersede delegation. Unknown or malformed scopes fail closed."""
    policy = delegation(data)
    routes = policy.get('routes')
    rule = routes.get(key) if isinstance(routes, dict) else None
    item = data['decision_register']['items'].get(key, {})
    if (not isinstance(rule, dict) or not valid_checks(rule) or not policy.get('version') or item.get('resolution') is not None
            or item.get('handling') != 'DECISION_REQUIRED' or rule.get('tasks') != item.get('tasks')
            or not rule.get('scope') or not rule.get('counterexample')):
        return {}
    return rule


def delegated(data, key):
    return route(data, key).get('mode') in ('L1', 'L2', 'ENGINEERING')


def same_authority(data, trusted, key):
    """A new policy, broader task list or changed disposition cannot authorise this candidate."""
    if not trusted or differs(delegation(data), delegation(trusted)):
        return False
    old = trusted['decision_register']['items'].get(key, {})
    new = data['decision_register']['items'].get(key, {})
    return bool(route(trusted, key)) and all(not differs(old.get(k), new.get(k))
                                            for k in (set(old) | set(new)) - FREE_ITEM_FIELDS)


# Each event is immutable once merged. A successor names the previous event for that task and rule.
EVENT_FIELDS = ('id', 'previous', 'task', 'rule', 'version', 'state', 'actor', 'date', 'context', 'choice',
                'alternative', 'basis', 'risk', 'counterexample', 'rollback', 'evidence', 'commit')
CLAIM_FIELDS_T2 = ('task', 'stage', 'actor', 'source', 'path', 'case')


def valid_text(value):
    return isinstance(value, str) and value.strip().upper() not in ('', '-', '?', 'TODO', 'TBD', 'N/A', '待填')


def risk_log(data, sources=False):
    """Check structure and evidence references. Only a reviewed test can establish real business semantics."""
    policy = delegation(data)
    version = policy.get('version')
    tasks = data['tasks']
    found, latest, ids = [], {}, set()

    def issue(message, task=None, key=None):
        found.append(finding('GOV-13', message, task=task, decision=key, field='ai_decisions'))

    if policy:
        routes = policy.get('routes')
        if (not isinstance(routes, dict) or not valid_text(version)
                or not isinstance(policy.get('local_rules'), dict)
                or not isinstance(policy.get('retired_versions', []), list)):
            issue('delegation 需要版本和规则表')
            return found, latest
        for key, spec in routes.items():
            if (not isinstance(spec, dict) or spec.get('mode') not in ('L1', 'L2', 'SPLIT', 'L3', 'ENGINEERING')
                    or not all(valid_text(spec.get(k)) for k in ('scope', 'counterexample'))
                    or not isinstance(spec.get('tasks'), list) or not valid_checks(spec)):
                issue(f'{key} 授权规则缺少有效层级、任务、范围、反例或验证项')
    events = data.get('ai_decisions', [])
    if not isinstance(events, list):
        issue('ai_decisions 必须是按时间追加的列表')
        return found, latest
    for index, event in enumerate(events):
        if (not isinstance(event, dict) or set(event) != set(EVENT_FIELDS)
                or not all(valid_text(event[k]) for k in EVENT_FIELDS if k not in ('previous', 'commit'))):
            issue(f'ai_decisions[{index}] 需填写完整风险记录，禁止附加审批字段')
            continue
        key, task, state = event['rule'], event['task'], event['state']
        pair = (task, key)
        prev = latest.get(pair, {}).get('id')
        if (not re.fullmatch(r'[A-Za-z0-9._-]+', event['id']) or event['id'] in ids
                or event['previous'] != prev):
            issue(f"{event['id']} 重号或未接续上一条 {prev}", task, key)
            continue
        ids.add(event['id'])
        latest[pair] = event
        if task not in tasks or state not in ('PLANNED', 'VERIFIED', 'REOPENED'):
            issue(f'{task} 任务或决策状态无效', task, key)
        try:
            datetime.date.fromisoformat(event['date'])
        except ValueError:
            issue('决策日期须为实际日期 YYYY-MM-DD', task, key)
        if claims_decision(event['choice']) or claims_decision(event['basis']):
            issue('风险台账不接受批准声明，使用规则版本及事实依据', task, key)
        if event['version'] == version:
            spec = policy['routes'].get(key) or {}
            if key not in policy['local_rules'] and (not isinstance(spec, dict)
                    or spec.get('mode') not in ('L1', 'L2', 'SPLIT')
                    or not isinstance(spec.get('tasks'), list) or task not in spec['tasks']):
                issue(f'{task} 不能自行决定 {key}', task, key)
        elif event['version'] not in policy.get('retired_versions', []):
            issue(f'{key} 授权版本不存在', task, key)
        if state != 'VERIFIED':
            if event['commit'] is not None:
                issue('未验证的记录不填验证提交', task, key)
            continue
        commit, path = event['commit'], event['evidence']
        if (not isinstance(commit, str) or not re.fullmatch('[0-9a-f]{40}', commit)
                or not path.startswith(('services/multisim/test/', 'docs/')) or '..' in Path(path).parts
                or not path.endswith(('.md', '.json', '.xml', '.log'))):
            issue(f'{key} 需要完整提交号及仓内验证报告路径', task, key)
        elif sources:
            name = 'telephony_core_service/' + path
            report = git('show', f'{commit}:{name}')
            if (not is_ancestor(commit, 'HEAD') or report.returncode or not (CORE / path).is_file()
                    or not all(token in report.stdout for token in (event['id'], task, key, event['version']))
                    or git('diff', '--quiet', commit, '--', name).returncode):
                issue(f'{key} 需可追溯的原始报告，包含记录号、任务号、规则及版本', task, key)
            elif event['version'] == version:
                for tag in evidence_tags(data, key):
                    if not any(valid_text(line.partition(tag)[2]) for line in report.stdout.splitlines() if tag in line):
                        issue(f'{task} 验证报告缺少 {tag} 的实测说明', task, key)
    return found, latest


def reviewed_card_slice(card):
    """Recognise the original component review, never a completed task or a review of new lock states."""
    admission = card.get('admission') or {}
    stages = card.get('stage_status') or {}
    component = admission.get('component_review') or {}
    return (card.get('status') == 'T1_T2_READY' and not card.get('depends_on')
            and not admission.get('host_remaining') and bool(admission.get('t3_done_scope'))
            and bool(admission.get('decision_exclusions', {}).get('LD-03'))
            and stages.get('T3') == stages.get('T4') == 'PARTIAL_CARD_COMPONENT_ONLY'
            and isinstance(component, dict) and set(component) == {'T3', 'T4'}
            and component.get('T3') == 'CARD_OWNER_FIX_VERIFIED'
            and component.get('T4') == 'CARD_COMPONENT_PASS; PUBLIC_API_AND_PRODUCT_NOT_RUN')


def risk_gaps(data, task, latest):
    """Never use a generic record to close a specific delegation or a human decision."""
    version = delegation(data).get('version')
    required = {key for key, item in pending_items(data, task)
                if route(data, key).get('mode') in ('L1', 'L2')}
    required.update(key for owner, key in latest if owner == task)
    for key in sorted(required):
        event = latest.get((task, key), {})
        if event.get('state') != 'VERIFIED' or event.get('version') != version:
            yield key


def log_changes(base, data):
    found = []
    for name in ('ai_decisions', 'legacy_test_claims', 'ai_reviews'):
        before, after = base.get(name, []), data.get(name, [])
        if not isinstance(after, list) or after[:len(before)] != before:
            found.append(finding('GOV-13', f'{name} 只能追加，不能覆盖或删除历史', field=name))
    if data.get('ai_decisions', []) != base.get('ai_decisions', []) and differs(delegation(base), delegation(data)):
        found.append(finding('GOV-13', '候选新增或修改授权不得同时使用该授权登记决策'))
    if differs(delegation(base), delegation(data)) and delegation(base) and (
            delegation(base).get('version') == delegation(data).get('version')):
        found.append(finding('GOV-13', '授权规则变更必须更换版本，明确重验范围'))
    return found


def task_references(data):
    """Yields (task, field path, decision number) for every decision cited by tasks and behavior facts."""
    for key, task in data['tasks'].items():
        for name, value in task.items():
            items = value.items() if isinstance(value, dict) else [('', value)]
            for sub, text in items:
                for ident in sorted(cited(json.dumps(text, ensure_ascii=False))):
                    yield key, f'tasks.{key}.{name}' + (f'.{sub}' if sub else ''), ident
    for key, fact in data['behavior_facts'].items():
        for row in fact.get('compatibility_evidence', []):
            for name in ('approved_decision', 'open_decision'):
                if row.get(name):
                    yield row['task_id'], f'behavior_facts.{key}.compatibility_evidence.{row["behavior_id"]}.{name}', \
                        normalize(row[name])


def production_references(root=PRODUCTION):
    """Yields (path, line, decision number) cited by Target production sources."""
    for path in sorted(root.rglob('*')):
        if path.suffix not in PRODUCTION_SUFFIXES or 'test' in path.relative_to(root).parts[:1]:
            continue
        name = path.relative_to(REPO).as_posix() if path.is_relative_to(REPO) else path.as_posix()
        for number, line in enumerate(path.read_text(encoding='utf-8', errors='replace').splitlines(), 1):
            for ident in sorted(cited(line)):
                yield name, number, ident


def completed(value):
    """Returns whether a stage value claims finished work; a not-done prefix cannot hide a done claim."""
    text = canonical_text(value or '')
    return bool(text) and (not text.startswith(NOT_DONE) or bool(DONE_WORDS.search(text)))


def sanitized(data):
    """
    Returns a copy without malformed entries, and GOV-11 findings that report them.

    Later rules read only the copy, so a malformed ledger is reported instead of crashing the checker. Dropped
    entries cannot satisfy any rule; an item with unreadable stages blocks the default stages.
    """
    data, found = copy.deepcopy(data), []
    register = data['decision_register']

    def bad(field, message, key=None, current=None):
        found.append(finding('GOV-11', message, decision=key, field=field, current=short(current)))

    for name in ('formal_decisions', 'historical_proposals', 'items'):
        section = register.get(name)
        if not isinstance(section, dict):
            bad(f'decision_register.{name}', f'decision_register.{name} 必须是对象', current=section)
            register[name] = {}
            continue
        for key in [key for key, row in section.items() if not isinstance(row, dict)]:
            bad(f'decision_register.{name}.{key}', f'{key} 必须是对象', key, section.pop(key))
    for key, row in register['items'].items():
        if not isinstance(row.get('tasks'), list):
            bad(f'decision_register.items.{key}.tasks', f'{key} 的 tasks 必须是列表', key, row.get('tasks'))
            row['tasks'] = []
        stages = row.get('blocked_stages', DEFAULT_STAGES)
        if not isinstance(stages, list) or not set(stages) <= {'T2', 'T3', 'T4', 'PRODUCT'}:
            bad(f'decision_register.items.{key}.blocked_stages', f'{key} 的 blocked_stages 只能取 T2、T3、T4、PRODUCT',
                key, stages)
            row['blocked_stages'] = list(DEFAULT_STAGES)
        if row.get('handling') in PENDING and row.get('resolution') is None:
            for name in ('title', 'blocks', 'decider_role'):
                if not isinstance(row.get(name), str) or not row[name]:
                    bad(f'decision_register.items.{key}.{name}', f'待裁决事项 {key} 缺少 {name}', key, row.get(name))
                    row[name] = f'（缺少 {name}）'
    tasks = data.get('tasks')
    if not isinstance(tasks, dict):
        bad('tasks', 'tasks 必须是对象', current=tasks)
        data['tasks'] = tasks = {}
    for key in [key for key, task in tasks.items() if not isinstance(task, dict)]:
        bad(f'tasks.{key}', f'任务 {key} 必须是对象', current=tasks.pop(key))
    for key, task in tasks.items():
        for name in ('stage_status', 'admission'):
            if task.get(name) is not None and not isinstance(task[name], dict):
                bad(f'tasks.{key}.{name}', f'{key} 的 {name} 必须是对象', current=task[name])
                task[name] = {}
        exclusions = (task.get('admission') or {}).get('decision_exclusions')
        if exclusions is not None and not isinstance(exclusions, dict):
            bad(f'tasks.{key}.admission.decision_exclusions', f'{key} 的 decision_exclusions 必须是对象',
                current=exclusions)
            task['admission']['decision_exclusions'] = {}
    for key, fact in (data.get('behavior_facts') or {}).items():
        rows = fact.get('compatibility_evidence') if isinstance(fact, dict) else None
        if isinstance(rows, list):
            kept = [row for row in rows if isinstance(row, dict) and row.get('task_id') and row.get('behavior_id')]
            if len(kept) != len(rows):
                bad(f'behavior_facts.{key}.compatibility_evidence', f'{key} 有证据行缺少 task_id 或 behavior_id')
            fact['compatibility_evidence'] = kept
    return data, found + shape_problems(data)


def shape_problems(data):
    """Reports approval states that rules would otherwise read as something they are not."""
    register, found = data['decision_register'], []
    for key, row in register.get('formal_decisions', {}).items():
        if row.get('status') not in OUTCOMES:
            found.append(finding('GOV-11', f'正式批准 {key} 的 status 必须是 {sorted(OUTCOMES)}', decision=key,
                                 field=f'decision_register.formal_decisions.{key}.status', current=row.get('status'),
                                 expected='APPROVED'))
    for key, row in register['items'].items():
        value = row.get('resolution')
        if value is not None and (not isinstance(value, dict) or value.get('outcome') not in OUTCOMES):
            found.append(finding('GOV-11', f'{key} 的 resolution 必须是对象且 outcome 属于 {sorted(OUTCOMES)}',
                                 decision=key, field=f'decision_register.items.{key}.resolution', current=value))
    return found


def consistency(data, sources=True):
    """Returns every contradiction between decisions, approvals and task states of one ledger."""
    data, found = sanitized(data)
    problems, latest = risk_log(data, sources)
    found += problems
    for task, entry in data['tasks'].items():
        stages = entry.get('stage_status') or {}
        if (any(completed(stages.get(stage)) for stage in ('T3', 'T4'))
                or entry.get('status') in ('ACCEPTED', 'REUSE_HOST_SAMPLE_PRODUCT_OPEN')):
            for key in risk_gaps(data, task, latest):
                found.append(finding('GOV-13', f'{task} 缺少 {key} 当前版本的验证记录', task=task, decision=key))
    known = catalogue(data)
    register, tasks = data['decision_register'], data['tasks']
    for task, field, ident in task_references(data):
        kind, state, _ = known.get(ident, (None, None, None))
        if kind is None:
            found.append(finding('GOV-01', f'{field} 引用了未登记的 {ident}', task=task, decision=ident, field=field,
                                 current=ident, expected='已登记的裁决编号'))
        elif kind == 'historical':
            found.append(finding('GOV-02', f'{field} 把未批准的历史提案 {ident} 当作依据', task=task, decision=ident,
                                 field=field, current=state, expected='删除引用，或改引对应的 LD 事项',
                                 basis='decision_register.historical_proposals.' + ident))
        elif state in CLOSED:
            found.append(finding('GOV-03', f'{field} 引用了状态为 {state} 的 {ident}', task=task, decision=ident,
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
                if stage in ('T3', 'T4') and completed(value) and key not in excluded and not delegated(data, key):
                    found.append(finding(
                        'GOV-04', f'{task_id} 的 {stage} 记为 {value}，而 {key} 尚未裁决',
                        task=task_id, decision=key, field=f'tasks.{task_id}.stage_status.{stage}', current=value,
                        expected=f'未完成，或在 admission.decision_exclusions 写明不含 {key} 的分支',
                        basis=f'decision_register.items.{key}: {row["handling"]}，阻塞 {row["blocks"]}',
                        human_role=row['decider_role']))
        own = ' '.join(json.dumps(row.get(name), ensure_ascii=False) for name in ('recommendation', 'target_status'))
        if claims_decision(own):
            found.append(finding('GOV-05', f'{key} 尚未裁决，但建议或现状写成了已裁决', decision=key,
                                 field=f'decision_register.items.{key}.recommendation', current=own[:120],
                                 expected='写成建议，裁决结论只写在 resolution', human_role=row['decider_role']))
    pending = dict(pending_items(data))
    for task_id, task in tasks.items():
        for name in CLAIM_FIELDS:
            value = task.get(name)
            parts = value.items() if isinstance(value, dict) else [('', value)]
            for sub, text in parts:
                text = json.dumps(text, ensure_ascii=False)
                for key in sorted(cited(text) & set(pending)):
                    if claims_decision(text):
                        field = f'tasks.{task_id}.{name}' + (f'.{sub}' if sub else '')
                        found.append(finding('GOV-05', f'{field} 说 {key} 已裁决', task=task_id, decision=key,
                                             field=field, current=text[:120], expected='裁决前不得声明已裁决',
                                             human_role=pending[key]['decider_role']))
        for key in ((task.get('admission') or {}).get('decision_exclusions') or {}):
            row = register['items'].get(key)
            undecided = row and decision_state(row) in ('AWAITING_DECISION', 'EVIDENCE_NEEDED')
            if not undecided or task_id not in row['tasks']:
                found.append(finding('GOV-11', f'{task_id} 排除了 {key}，但它不是本任务的待裁决事项', task=task_id,
                                     decision=key, field=f'tasks.{task_id}.admission.decision_exclusions'))
    for key, row in register['items'].items():
        resolution = resolution_of(row)
        if resolution and resolution.get('outcome') == 'APPROVED':
            found += [finding('GOV-06', f'{key}：{text}', decision=key,
                              field=f'decision_register.items.{key}.resolution.approval')
                      for text in approval_problems(key, data)]
            extra = set(resolution.get('tasks') or row['tasks']) - set(row['tasks'])
            if extra:
                found.append(finding('GOV-10', f'{key} 的批准包含事项未列出的任务 {sorted(extra)}', decision=key,
                                     field=f'decision_register.items.{key}.resolution.tasks'))
    found += conflict_problems(data)
    found += historical_problems(data)
    found += formal_problems(data)
    found += scope_problems(data, known)
    if sources:
        for path, line, ident in production_references():
            kind, state, _ = known.get(ident, (None, None, None))
            if kind is None or kind == 'historical' or state not in ('APPROVED', 'PRESERVE_LEGACY', 'COVERED'):
                found.append(finding('GOV-12', f'{path}:{line} 引用了 {ident}（{state or "未登记"}）',
                                     decision=ident, file=path, field=f'line {line}', current=state))
    return found


def conflict_problems(data):
    """Rejects two effective decisions on the same behavior unless one supersedes the other."""
    owners, found = {}, []
    register = data['decision_register']
    rows = [(key, row.get('behavior_scope') or [], []) for key, row in register.get('formal_decisions', {}).items()
            if row.get('status') == 'APPROVED']
    rows += [(key, resolution_of(row).get('behavior_scope') or [], resolution_of(row).get('supersedes') or [])
             for key, row in register['items'].items() if decision_state(row) == 'APPROVED']
    superseded = {old for _, _, olds in rows for old in olds}
    for key, scope, _ in rows:
        if key in superseded:
            continue
        for behavior in scope:
            other = owners.setdefault(behavior, key)
            if other != key:
                found.append(finding('GOV-07', f'{other} 和 {key} 都裁决了 {behavior}', decision=key,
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
            found.append(finding('GOV-08', f'历史提案 {key} 被标为 {row.get("approval")}', decision=key,
                                 field=f'decision_register.historical_proposals.{key}.approval',
                                 current=row.get('approval'), expected='NOT_APPROVED'))
        if key in formal or key in register['items']:
            found.append(finding('GOV-08', f'历史提案 {key} 同时被登记为裁决', decision=key, field='decision_register'))
    return found


def formal_problems(data, contracts=None):
    """Checks that the formal index points at its record and that the approved-difference list holds only approvals."""
    register, found = data['decision_register'], []
    formal = register.get('formal_decisions', {})
    for key, row in formal.items():
        text = read_record(row.get('source') or '') if row.get('source') else None
        if text is None or key not in cited(text):
            found.append(finding('GOV-09', f'{key} 的原文 {row.get("source")} 不存在或没有写到它', decision=key,
                                 field=f'decision_register.formal_decisions.{key}.source'))
    if contracts is None:
        path = CORE / CONTRACTS
        if not path.is_file():
            return found + [finding('GOV-09', f'{CONTRACTS} 不存在，无法核对批准差异清单',
                                    file=f'telephony_core_service/{CONTRACTS}')]
        contracts = json.loads(path.read_text(encoding='utf-8')).get('contracts', {})
    for key, row in contracts.items():
        if row.get('status') == 'APPROVED_TARGET_BEHAVIOR' and formal.get(key, {}).get('status') != 'APPROVED':
            found.append(finding('GOV-08' if key in register.get('historical_proposals', {}) else 'GOV-09',
                                 f'批准差异清单列出了 {key}，它不是正式批准', decision=key,
                                 file=f'telephony_core_service/{CONTRACTS}', field=f'contracts.{key}'))
    return found


def scope_problems(data, known):
    """Rejects an approved difference used by a task outside the approval's scope."""
    found = []
    for fact in data['behavior_facts'].values():
        for row in fact.get('compatibility_evidence', []):
            key = normalize(row['approved_decision']) if row.get('approved_decision') else None
            if not key or known.get(key, ('',))[0] != 'formal':
                continue
            scope = known[key][2].get('scope_tasks') or []
            if 'ALL' not in scope and row['task_id'] not in scope:
                found.append(finding('GOV-10', f"{row['behavior_id']} 在 {key} 的范围 {scope} 之外使用它",
                                     task=row['task_id'], decision=key,
                                     field=f"compatibility_evidence.{row['behavior_id']}.approved_decision"))
    return found


def git(*args):
    return subprocess.run(['git', '-C', str(REPO), *args], capture_output=True, text=True)


def commit_of(name):
    """Returns the commit a name points at, or None."""
    return git('rev-parse', '--verify', '--quiet', name + '^{commit}').stdout.strip() or None


def is_ancestor(older, newer):
    return git('merge-base', '--is-ancestor', older, newer).returncode == 0


def trusted_base(requested=None):
    """
    Returns (commit, how it was chosen), or (None, why none is trusted).

    A trusted base is already delivered: the merge base of HEAD and origin/main, or the commit that CI names in
    SIM_GOVERNANCE_TRUSTED_BASE. A base given with --base must be that same commit, so a candidate can neither name
    itself nor pick an older main whose rules were weaker.
    """
    upstream = commit_of('origin/main')
    pinned = os.environ.get('SIM_GOVERNANCE_TRUSTED_BASE')
    if pinned:
        expected = commit_of(pinned)
        how = 'CI 指定的可信基线（SIM_GOVERNANCE_TRUSTED_BASE）'
        if not expected or not is_ancestor(expected, 'HEAD'):
            return None, f'SIM_GOVERNANCE_TRUSTED_BASE={pinned} 不是 HEAD 的祖先提交'
    elif upstream:
        expected = git('merge-base', 'HEAD', upstream).stdout.strip() or None
        how = 'HEAD 与 origin/main 的合并基点'
        if not expected:
            return None, 'HEAD 与 origin/main 没有共同提交'
    else:
        return None, 'origin/main 不可用，无法核实可信基线：请先 git fetch，CI 用 SIM_GOVERNANCE_TRUSTED_BASE 指定'
    if requested and commit_of(requested) != expected:
        return None, f'--base {requested} 不是{how} {expected[:12]}，不能作为可信基线'
    return expected, (f'--base {requested}，即' if requested else '') + how


def load_at(commit, path=TASKS_PATH):
    """Reads a JSON file of a commit, or None when the commit does not contain it."""
    shown = git('show', f'{commit}:{path}')
    return json.loads(shown.stdout) if shown.returncode == 0 else None


def changed_files(base):
    """Lists files that differ between the base and the working tree, untracked ones and both sides of a move."""
    tracked = git('diff', '--name-only', '--no-renames', '-z', base).stdout.split('\0')
    untracked = git('ls-files', '--others', '--exclude-standard', '-z').stdout.split('\0')
    return sorted({path for path in tracked + untracked if path})


def differs(old, new):
    return json.dumps(old, ensure_ascii=False, sort_keys=True) != json.dumps(new, ensure_ascii=False, sort_keys=True)


def short(value):
    text = json.dumps(value, ensure_ascii=False)
    return text if len(text) <= 160 else text[:157] + '...'


def changed_keys(old, new):
    """Returns the keys whose values differ between two dictionaries."""
    old, new = old or {}, new or {}
    return sorted(key for key in set(old) | set(new) if differs(old.get(key), new.get(key)))


def register_changes(base_data, data):
    """Every change of the register needs a reviewer, except evidence and proposal text and new open questions."""
    found = []
    old_reg, new_reg = base_data['decision_register'], data['decision_register']
    for key in changed_keys(old_reg.get('formal_decisions'), new_reg.get('formal_decisions')):
        old, new = old_reg.get('formal_decisions', {}).get(key), new_reg.get('formal_decisions', {}).get(key)
        state = '新增' if old is None else '删除' if new is None else '修改'
        fields = changed_keys(old, new) if old and new else []
        found.append(finding('AUTH-01', f'正式批准 {key} 被{state}' + (f'：{", ".join(fields)}' if fields else ''),
                             severity='review', decision=key, field=f'decision_register.formal_decisions.{key}',
                             current=short(new), expected=short(old), basis='可信基线中的正式批准'))
    for key in changed_keys(old_reg.get('historical_proposals'), new_reg.get('historical_proposals')):
        old, new = old_reg.get('historical_proposals', {}).get(key), new_reg.get('historical_proposals', {}).get(key)
        state = '新增' if old is None else '删除' if new is None else '修改'
        severity = 'violation' if new and new.get('approval', 'NOT_APPROVED') != 'NOT_APPROVED' else 'review'
        found.append(finding('AUTH-02', f'历史提案 {key} 被{state}', severity=severity, decision=key,
                             field=f'decision_register.historical_proposals.{key}', current=short(new),
                             expected=short(old)))
    old_items, new_items = old_reg['items'], new_reg['items']
    for key in sorted(set(old_items) | set(new_items)):
        old, new = old_items.get(key), new_items.get(key)
        field = f'decision_register.items.{key}'
        if new is None:
            found.append(finding('AUTH-03', f'{key} 被删除', severity='review', decision=key, field=field,
                                 expected=short(old)))
            continue
        if old is None:
            if new.get('resolution') is not None:
                found.append(finding('AUTH-01', f'新增的 {key} 带有结论', severity='review', decision=key,
                                     field=field + '.resolution', current=short(new.get('resolution'))))
            elif new.get('handling') not in PENDING:
                found.append(finding('AUTH-03', f'新增的 {key} 声明为 {new.get("handling")}，不需要裁决',
                                     severity='review', decision=key, field=field + '.handling',
                                     current=new.get('handling'), expected='由架构负责人确认归类'))
            continue
        # An item without blocked_stages blocks T3 and T4, as in every other rule.
        old, new = dict({'blocked_stages': DEFAULT_STAGES}, **old), dict({'blocked_stages': DEFAULT_STAGES}, **new)
        for name in changed_keys(old, new):
            if name in FREE_ITEM_FIELDS:
                continue
            rule = 'AUTH-01' if name == 'resolution' else 'AUTH-03'
            found.append(finding(rule, f'{key} 的 {name} 被修改', severity='review', decision=key,
                                 field=f'{field}.{name}', current=short(new.get(name)),
                                 expected=short(old.get(name))))
    for name in changed_keys({k: v for k, v in old_reg.items() if k not in ('items', 'formal_decisions',
                                                                            'historical_proposals', 'updated')},
                             {k: v for k, v in new_reg.items() if k not in ('items', 'formal_decisions',
                                                                            'historical_proposals', 'updated')}):
        old, new = old_reg.get(name), new_reg.get(name)
        if name == 'governance' and old and new:
            name = 'governance: ' + ', '.join(key for key in changed_keys(old, new) if key != 'updated')
            if name == 'governance: ':
                continue
        found.append(finding('AUTH-06' if name.startswith('governance') else 'AUTH-03', f'decision_register.{name} 被修改',
                             severity='review', field=f'decision_register.{name.split(":")[0]}'))
    return found


def list_shrank(old, new):
    """Returns the entries of a list that the new value no longer has."""
    if not isinstance(old, list):
        return []
    return [item for item in old if item not in (new if isinstance(new, list) else [])]


def task_changes(base_data, data):
    """Scopes, acceptance and open gaps of tasks and facts change only through review."""
    found = []
    base_data, data = sanitized(base_data)[0], sanitized(data)[0]
    waiting = {}
    for decision, row in pending_items(base_data):
        if delegated(base_data, decision) and same_authority(data, base_data, decision):
            continue
        if set(row.get('blocked_stages', DEFAULT_STAGES)) & {'T3', 'T4'}:
            for task_id in row['tasks']:
                waiting.setdefault(task_id, []).append((decision, row['decider_role']))
    for key in sorted(set(base_data['tasks']) | set(data['tasks'])):
        old, task = base_data['tasks'].get(key), data['tasks'].get(key)
        if old is None:
            found.append(finding('AUTH-04', f'新增任务 {key}，其范围和验收需要评审', severity='review', task=key,
                                 field=f'tasks.{key}'))
            continue
        if task is not None and key in waiting:
            # Text cannot prove that a claim avoids the undecided branch; a person reads every such claim.
            claims = {f'stage_status.{stage}': ((old.get('stage_status') or {}).get(stage),
                                                (task.get('stage_status') or {}).get(stage)) for stage in ('T3', 'T4')}
            claims['claim_notes'] = (old.get('claim_notes'), task.get('claim_notes'))
            strip = lambda value: {k: v for k, v in (value or {}).items() if k != 'decision_exclusions'}
            claims['admission'] = (strip(old.get('admission')), strip(task.get('admission')))
            for name, (before, after) in claims.items():
                if differs(before, after):
                    decisions = '、'.join(decision for decision, _ in waiting[key])
                    found.append(finding('AUTH-04', f'{key} 有待裁决事项 {decisions}，其 {name} 被修改', severity='review',
                                         task=key, decision=waiting[key][0][0], field=f'tasks.{key}.{name}',
                                         current=short(after), expected=short(before),
                                         human_role=waiting[key][0][1]))
        if task is None:
            found.append(finding('AUTH-04', f'任务 {key} 被删除', severity='review', task=key, field=f'tasks.{key}'))
            continue
        for name in TASK_PROTECTED:
            if name == 'permitted_scope':
                grown = sorted(set(task.get(name) or []) - set(old.get(name) or []))
                if grown:
                    found.append(finding('AUTH-04', f'{key} 的 permitted_scope 扩大了', severity='review', task=key,
                                         field=f'tasks.{key}.permitted_scope', current=grown))
            elif differs(old.get(name), task.get(name)):
                found.append(finding('AUTH-04', f'{key} 的 {name} 被修改', severity='review', task=key,
                                     field=f'tasks.{key}.{name}', current=short(task.get(name)),
                                     expected=short(old.get(name))))
        new_ex = (task.get('admission') or {}).get('decision_exclusions') or {}
        old_ex = (old.get('admission') or {}).get('decision_exclusions') or {}
        for decision in changed_keys(old_ex, new_ex):
            found.append(finding('AUTH-04', f'{key} 的完成声明对 {decision} 的排除被新增或修改', severity='review',
                                 task=key, decision=decision, field=f'tasks.{key}.admission.decision_exclusions',
                                 current=new_ex.get(decision), expected=old_ex.get(decision), human_role='架构负责人'))
        old_plan, new_plan = old.get('compatibility_testing') or {}, task.get('compatibility_testing') or {}
        for name in sorted(old_plan):
            lost = list_shrank(old_plan[name], new_plan.get(name))
            if lost or (not isinstance(old_plan[name], list) and differs(old_plan[name], new_plan.get(name))):
                found.append(finding('AUTH-04', f'{key} 的 compatibility_testing.{name} 被删减或修改',
                                     severity='review', task=key, field=f'tasks.{key}.compatibility_testing.{name}',
                                     current=short(new_plan.get(name)), expected=short(old_plan[name])))
    for key, old in base_data['behavior_facts'].items():
        new = data['behavior_facts'].get(key) or {}
        for name in ('open_items', 'compatibility_evidence', 'decisions'):
            lost = list_shrank(old.get(name), new.get(name))
            if name == 'compatibility_evidence':
                kept = {row.get('behavior_id') for row in new.get(name) or []}
                lost = [row for row in old.get(name) or [] if row.get('behavior_id') not in kept]
            if lost:
                found.append(finding('AUTH-04', f'{key} 的 {name} 少了 {len(lost)} 项', severity='review',
                                     field=f'behavior_facts.{key}.{name}', expected=short(lost)))
    if differs(base_data.get('shared_file_ownership'), data.get('shared_file_ownership')):
        found.append(finding('AUTH-04', '共享文件归属 shared_file_ownership 被修改', severity='review',
                             field='shared_file_ownership'))
    old_plan = (base_data.get('legacy_evidence_review') or {}).get('compatibility_evidence_migration') or {}
    new_plan = (data.get('legacy_evidence_review') or {}).get('compatibility_evidence_migration') or {}
    for name in ('retired_behaviors', 'trigger_changes'):
        if differs(old_plan.get(name), new_plan.get(name)):
            found.append(finding('AUTH-04', f'compatibility_evidence_migration.{name} 被修改', severity='review',
                                 field=f'legacy_evidence_review.compatibility_evidence_migration.{name}',
                                 current=short(new_plan.get(name)), expected=short(old_plan.get(name))))
    return found


def approval_records(data):
    """Maps the repository path of every record that an approval of the ledger rests on to the decisions it holds."""
    register, found = sanitized(data)[0]['decision_register'], {}
    sources = [(key, row.get('source')) for key, row in register.get('formal_decisions', {}).items()]
    sources += [(key, ((resolution_of(row) or {}).get('approval') or {}).get('record'))
                for key, row in register['items'].items() if decision_state(row) == 'APPROVED']
    for key, record in sources:
        if isinstance(record, str) and record:
            path = record.split('#', 1)[0]
            for name in {path, f'{CORE.relative_to(REPO).as_posix()}/{path}'}:
                found.setdefault(name, []).append(key)
    return found


def changes(base_data, data, files, policy_trusted=True):
    """Classifies authority-relevant differences between a trusted ledger and the candidate."""
    found = []
    governance = (base_data or {}).get('decision_register', {}).get('governance') or \
        data['decision_register'].get('governance', {})
    if not policy_trusted:
        found.append(finding('AUTH-06', '可信基线没有治理规则，本次使用了候选版本的规则', severity='review'))
    records = approval_records(base_data) if base_data else {}
    shared = (base_data or {}).get('shared_file_ownership', [])
    component_prefix = f'{CORE.relative_to(REPO).as_posix()}/'
    for path in files:
        if path in records:
            found.append(finding('AUTH-01', f'{path} 是可信基线中 {"、".join(records[path])} 的批准原文，被修改',
                                 severity='review', file=path, decision=records[path][0],
                                 basis='可信基线中的批准记录'))
            continue
        for rule in governance.get('protected_paths', []):
            if any(fnmatch.fnmatch(path, pattern) for pattern in rule['paths']):
                own = path.rsplit('/', 1)[-1] in ('decision_governance.py', 'task_board.py', 'behavior_evidence.py',
                                                  '_paths.py')
                category = 'MAINTAINER_REVIEW' if rule['authority'] == 'MAINTAINER_REVIEW' else 'ARCHITECT_DECISION'
                found.append(finding('AUTH-06' if own else 'AUTH-05', f"{path}：{rule['kind']}", severity='review',
                                     file=path, human_role=rule['role'], category=category,
                                     basis=f"protected_paths：{rule['authority']}"))
                break
        else:
            if path in GENERATED_OR_FIELD_CHECKED:
                continue
            for entry in shared:
                if any(fnmatch.fnmatchcase(path, component_prefix + pattern + ('*' if pattern.endswith('/') else ''))
                       for pattern in entry.get('paths', [])):
                    found.append(finding('AUTH-05', f"{path}：{entry['files']}", severity='review', file=path,
                                         human_role=entry['maintainer_role'], basis='shared_file_ownership'))
                    break
    if base_data is None:
        return found
    # Malformed entries are compared as absent: removing or breaking one is reported like a deletion.
    base_clean, clean = sanitized(base_data)[0], sanitized(data)[0]
    if differs(base_data.get('development_guide', {}).get('admission_rules'),
               data.get('development_guide', {}).get('admission_rules')):
        found.append(finding('AUTH-06', '任务准入规则变更', severity='review', field='development_guide.admission_rules'))
    return found + log_changes(base_clean, clean) + register_changes(base_clean, clean) + task_changes(base_clean, clean)


def added_cases(before, after):
    """Allow a contiguous test-only insertion just before the final namespace close of these four files."""
    end = re.search(rb'(?m)^}[ \t]*(?://[^\r\n]*)?\r?\n?\Z', before)
    if (not end or not after.startswith(before[:end.start()]) or not after.endswith(end.group())
            or len(after) <= len(before)):
        return []
    block = after[end.start():-len(end.group())].decode('utf-8')
    if not block.endswith('\n') or re.search(r'#|\\\r?\n|R"', block):
        return []
    token = r"""//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'"""
    code = re.sub(token, ' ', block)
    if re.search(r"""["']|/\*|\*/|\b(?:static|extern|thread_local|GTEST_SKIP|DISABLED_\w*)\b""", code):
        return []
    start = re.compile(r'\s*TEST(?:_F)?\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)\s*\{')
    cases = []
    while code.strip():
        match = start.match(code)
        if not match:
            return []
        depth = 1
        for pos in range(match.end(), len(code)):
            depth += (code[pos] == '{') - (code[pos] == '}')
            if depth == 0:
                break
        if depth or not code[match.end():pos].strip():
            return []
        cases.append('.'.join(match.groups()))
        code = code[pos+1:]
    return cases


def legacy_append_check(base, original, current, files):
    """The base, not the applicant, selects eligible tasks and files. Identity is independently reviewed."""
    policy = delegation(original)
    paths = policy.get('legacy_paths', [])
    if not paths:
        return []
    before, after = original.get('legacy_test_claims', []), current.get('legacy_test_claims', [])
    if not isinstance(after, list):
        return [finding('GOV-14', 'legacy_test_claims 必须为列表')]
    claims = after[len(before):]
    changed = {path for path in paths if 'telephony_core_service/' + path in files}
    if not changed and not claims:
        return []
    if changed and not claims:
        return [finding('AUTH-05', '未登记 LD-28 追加授权，须按普通共享文件变更事前取得许可并复核',
                        severity='review', human_role='测试工程维护人', category='MAINTAINER_REVIEW',
                        field=APPEND_TARGET, current=sorted(changed))]
    if not same_authority(current, original, 'LD-28') or route(original, 'LD-28').get('mode') != 'ENGINEERING':
        return [finding('GOV-14', 'LD-28 未在可信基线生效')]
    requested, actual = [], []
    for claim in claims:
        if (not isinstance(claim, dict) or set(claim) != set(CLAIM_FIELDS_T2)
                or not all(valid_text(v) for v in claim.values()) or claim['stage'] != 'T2'
                or claim['path'] not in paths or claim['source'] == claim['task']
                or original['tasks'].get(claim['task'], {}).get('task_kind') != 'BUSINESS_MIGRATION'):
            return [finding('GOV-14', '需核对任务、T2、领取人及来源、授权路径和用例名')]
        requested.append((claim['path'], claim['case']))
    for path in sorted(changed):
        name = 'telephony_core_service/' + path
        old = subprocess.run(['git', 'show', f'{base}:{name}'], cwd=REPO, capture_output=True)
        target = REPO / name
        cases = (added_cases(old.stdout, target.read_bytes()) if old.returncode == 0
                 and target.is_file() and not target.is_symlink() else [])
        existing = set(re.findall(rb'\bTEST(?:_F)?\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)', old.stdout))
        if not cases or any(tuple(name.encode().split(b'.')) in existing for name in cases):
            return [finding('GOV-14', f'{path} 只允许在末尾命名空间关闭前追加独立测试', file=name)]
        actual.extend((path, case) for case in cases)
    if sorted(requested) != sorted(actual) or len(set(actual)) != len(actual):
        return [finding('GOV-14', '新增用例与本次领取记录不一一对应')]
    return [finding('AUTH-05', 'LD-28 已追加独立用例，请复核身份、隔离、发现及单跑和合跑证据',
                    severity='review', human_role='测试工程维护人和业务 Owner', category='MAINTAINER_REVIEW',
                    field=APPEND_TARGET, current=sorted(changed))]


# ai-review:begin  A candidate that changes this block, the policy or the guide section needs a person.
REVIEW_FIELDS = ('id', 'principle', 'target', 'digest', 'outcome', 'reviewer', 'date', 'commit', 'report')
REVIEW_GUIDE = 'telephony_core_service/docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md'
APPEND_TARGET = 'legacy_test_append'
TASK_FIELD = re.compile(r'tasks\.(.+?)\.(behavior_contracts|compatibility_testing\.missing_evidence)')
FACT_FIELD = re.compile(r'behavior_facts\.(.+?)\.open_items')
CASE = re.compile(r'^\s*TEST(?:_F|_P)?\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)', re.M)


def ai_review(data):
    """The policy that lets an AI session confirm that a protected change relaxes nothing."""
    policy = ((data or {}).get('decision_register', {}).get('governance') or {}).get('ai_review')
    return policy if isinstance(policy, dict) and isinstance(policy.get('principles'), dict) else {}


def text_at(commit, path):
    """Returns a file of a commit, or None when the commit does not contain it."""
    shown = subprocess.run(['git', '-C', str(REPO), 'show', f'{commit}:{path}'], capture_output=True)
    return shown.stdout.decode('utf-8', 'replace') if shown.returncode == 0 else None


def current_text(path):
    """Returns a regular file of the checkout, or None."""
    target = REPO / path
    return target.read_bytes().decode('utf-8', 'replace') if target.is_file() and not target.is_symlink() else None


def reserved_part(path, text):
    """Returns the part of a file that defines this review and therefore stays with people."""
    if path == REVIEW_GUIDE:
        return (text or '').partition('<a id="ai-review"></a>')[2].partition('<a id="')[0]
    if path == CHECKER_PATH:
        return (text or '').partition('# ai-review:begin')[2].rpartition('# ai-review:end')[0]
    return ''


def removed_lines(base, path):
    """Lists the distinct lines with content that a change removed or replaced."""
    rows, inside = [], False
    for line in git('diff', '--no-ext-diff', '--no-color', '--no-renames', '-U0', base, '--', path).stdout.splitlines():
        inside = inside or line.startswith('@@')
        if inside and line.startswith('-') and re.search(r'\w', line):
            rows.append(line[1:].strip())
    return list(dict.fromkeys(rows))


def named_tasks(text, tasks):
    """Returns the tasks that a text names, either one card (P5.1-T01) or its package (P5.1)."""
    names = set(re.findall(r'(?<![\w.])P\d+\.\d+(?:-T\d+)?(?![\w-])', text, re.A))
    return {key for key in tasks if key in names or key.partition('-')[0] in names}


def field_value(data, field):
    """Returns the value of a reviewable ledger field."""
    task, fact = TASK_FIELD.fullmatch(field), FACT_FIELD.fullmatch(field)
    if fact:
        return ((data.get('behavior_facts') or {}).get(fact.group(1)) or {}).get('open_items')
    value = ((data.get('tasks') or {}).get(task.group(1)) or {}) if task else data
    for name in (task.group(2) if task else field).split('.'):
        value = (value or {}).get(name)
    return value


def closed_gaps(old, new):
    """Returns (problem, texts) of the gaps that a change removed. Only a test can close a gap here."""
    lost = list_shrank(old, new)
    texts = [' '.join(str(item.get('item') if isinstance(item, dict) else item).split()) for item in lost]
    if any(isinstance(item, dict) and item.get('kind') not in ('test', 'source') for item in lost):
        return '删除的缺口需要产品或真机证据', texts
    return None if lost else '没有可核对的缺口变化', texts


def registered_cases():
    """Returns every test case that the current checkout defines."""
    root = CORE / 'services/multisim/test/cases'
    return {'.'.join(match.groups()) for path in root.rglob('*') if path.suffix in ('.cpp', '.h')
            for match in CASE.finditer(path.read_text(encoding='utf-8', errors='replace'))}


def contract_problem(task, old, new, base_data, data):
    """A requirement may leave a task only for a named task that already states it word for word."""
    if not isinstance(old, list) or not isinstance(new, list):
        return '合约不是列表'
    others = {key for key in set(base_data['tasks']) & set(data['tasks']) if key != task}
    added = ' '.join(str(row) for row in new if row not in old)
    for row in (row for row in old if row not in new):
        if not any(row in (data['tasks'][key].get('behavior_contracts') or [])
                   and row in (base_data['tasks'][key].get('behavior_contracts') or [])
                   for key in named_tasks(added, others)):
            return f'改写后的合约所点名的任务中没有原文保留“{short(row)}”'
    return None


def ownership_problem(old, new):
    """Every registered path keeps its row, its reviewers and its editing limits."""
    clauses = lambda row: {part for part in re.split('[；;]', str(row.get('editors') or '')) if part}
    fixed = lambda row: {key: value for key, value in row.items() if key not in ('files', 'paths', 'editors')}
    if not isinstance(new, list) or not all(isinstance(row, dict) for row in new):
        return '共享文件归属不是列表'
    for row in old:
        for path in row.get('paths', []):
            if not any(path in (other.get('paths') or []) and fixed(other) == fixed(row)
                       and clauses(row) <= clauses(other) for other in new):
                return f'{path} 的归属、评审角色或编辑限制被减少或修改'
    return None


def append_problem(old, new):
    """Returns (problem, added cases): old text stays intact, includes may be added, new tests go to the end."""
    end = re.search(r'(?m)^}[ \t]*(?://[^\r\n]*)?\r?\n?\Z', old or '')
    if not end or not (new or '').endswith(end.group()):
        return '文件被删除，或末尾的命名空间结束行被改动', []
    body = old[:end.start()]
    include = max((match.end() for match in re.finditer(r'(?m)^#include\b.*\n', body)), default=0)
    head, rest = body[:include].splitlines(), body[include:]
    place = new.find(rest)
    if place < 0:
        return '旧用例或已有代码被修改', []
    kept = iter(head)
    expected = next(kept, None)
    for line in new[:place].splitlines():
        if line == expected:
            expected = next(kept, None)
        elif line.strip() and not re.fullmatch(r'#include\s+(?:"[^"]+"|<[^>]+>)\s*', line):
            return '文件头部除新增 #include 外还有改动', []
    if expected is not None:
        return '文件头部的已有内容被删除', []
    block = new[place + len(rest):-len(end.group())]
    cases = ['.'.join(match.groups()) for match in CASE.finditer(block)]
    known = {'.'.join(match.groups()) for match in CASE.finditer(old)}
    if re.search(r'(?m)^\s*#|\b(?:GTEST_SKIP|DISABLED_\w*)\b', block):
        return '新增内容含预处理指令、跳过或禁用用例', cases
    if not cases or len(set(cases)) != len(cases) or known & set(cases):
        return '没有新增用例，或用例重名', cases
    return None, cases


def review_subject(row, base, base_data, data):
    """Describes what an AI session would have to confirm for one finding, or None when a person must decide."""
    policy, field = ai_review(base_data), row.get('field') or ''
    task = TASK_FIELD.fullmatch(field)
    old, new = field_value(base_data, field), field_value(data, field)
    if row['rule'] == 'AUTH-04' and task and task.group(2) == 'behavior_contracts':
        principle, target, requires = 'REQUIREMENT_KEPT', field, ['[carried]', '[weakening]']
        problem = contract_problem(task.group(1), old, new, base_data, data)
    elif row['rule'] == 'AUTH-04' and (task or FACT_FIELD.fullmatch(field)):
        principle, target = 'GAPS_CLOSED_BY_EVIDENCE', field
        problem, texts = closed_gaps(old, new)
        requires = [f'[{proof}] {text}' for text in texts for proof in ('closed', 'mutation')]
    elif row['rule'] == 'AUTH-04' and field == 'shared_file_ownership':
        principle, target, requires = 'PROTECTION_GROWS', field, ['[weakening]']
        problem = ownership_problem(old or [], new)
    elif row['rule'] == 'AUTH-05' and field == APPEND_TARGET:
        principle, target, requires, problem = 'TESTS_APPEND_ONLY', field, ['[isolation]'], None
        names = ['telephony_core_service/' + path for path in row['current']]
        old, new = {name: text_at(base, name) for name in names}, {name: current_text(name) for name in names}
        for name in names:
            fault, cases = append_problem(old[name], new[name])
            problem = problem or (f'{name}：{fault}' if fault else None)
            requires += [f'[{run}] {case}' for case in cases for run in ('alone', 'together')]
    elif row['rule'] in ('AUTH-05', 'AUTH-06') and str(row.get('basis')).startswith('protected_paths'):
        principle, target = 'TIGHTEN_ONLY', row['file']
        kind = next((rule['kind'] for rule in base_data['decision_register']['governance'].get('protected_paths', [])
                     if any(fnmatch.fnmatch(target, pattern) for pattern in rule['paths'])), None)
        old, new = text_at(base, target), current_text(target)
        if (kind not in policy.get('kinds', [])
                or any(fnmatch.fnmatch(target, pattern) for pattern in policy.get('excluded_paths', []))
                or reserved_part(target, old) != reserved_part(target, new)):
            return None
        problem = '文件被删除或不是普通文件' if new is None else None
        requires = ['[weakening]', '[replay]'] + [f'[removed] {line}' for line in removed_lines(base, target)]
    else:
        return None
    if principle not in policy.get('principles', {}):
        return None
    content = json.dumps([principle, target, old, new], ensure_ascii=False, sort_keys=True)
    return {'principle': principle, 'target': target, 'digest': hashlib.sha256(content.encode()).hexdigest(),
            'problem': problem, 'requires': requires}


def reviewed_paths(subject, row):
    """Returns the files that a review covers; none for a ledger field."""
    if subject['principle'] == 'TESTS_APPEND_ONLY':
        return ['telephony_core_service/' + path for path in row['current']]
    return [subject['target']] if subject['principle'] == 'TIGHTEN_ONLY' else []


def committed_before(commit, subject, row, data):
    """Returns whether the reviewed content was already committed when the review commit was made."""
    paths = reviewed_paths(subject, row)
    if paths:
        return all(text_at(commit + '^', path) == current_text(path) for path in paths)
    return not differs(field_value(load_at(commit + '^') or {}, subject['target']), field_value(data, subject['target']))


def record_problem(record, subject, row, base, data):
    """Checks one record against the reviewed content and its report. Who reviews does not matter; the evidence does."""
    if (not isinstance(record, dict) or set(record) != set(REVIEW_FIELDS)
            or not all(valid_text(value) for value in record.values()) or record['outcome'] not in ('ACCEPT', 'RETURN')):
        return '记录字段不完整，或结论不是 ACCEPT、RETURN'
    if record['principle'] != subject['principle'] or record['digest'] != subject['digest']:
        return '原则或内容摘要不符，复核后内容又有变化'
    commit, report = record['commit'], record['report']
    if (not re.fullmatch('[0-9a-f]{40}', commit) or '..' in Path(report).parts or not report.endswith('.md')
            or not report.startswith(('docs/', 'services/multisim/test/docs/'))):
        return '需要完整提交号，以及 docs 或测试 docs 内的 Markdown 报告'
    name = f'telephony_core_service/{report}'
    touched = git('diff-tree', '--no-commit-id', '--name-only', '-r', '-z', commit).stdout.split('\0')
    if (not is_ancestor(commit, 'HEAD') or is_ancestor(commit, base) or name not in touched
            or text_at(commit, name) != current_text(name)):
        return '报告须由本次候选中的复核提交加入，且之后没有改动'
    if not committed_before(commit, subject, row, data):
        return '被复核的改动须先提交，再单独提交对该版本的自审报告'
    lines = [line.strip() for line in current_text(name).splitlines()]
    expected = {f"Review: {record['id']}", f"Target: {subject['target']}", f"Principle: {subject['principle']}",
                f"Digest: {subject['digest']}", f"Result: {record['outcome']}"}
    if not expected <= set(lines):
        return '报告缺少 Review、Target、Principle、Digest 或 Result 行'
    if record['outcome'] == 'ACCEPT' and subject['problem']:
        return f"不能接受：{subject['problem']}"
    for tag in subject['requires'] if record['outcome'] == 'ACCEPT' else ['[reason]']:
        if not any(line.startswith(tag + ' ') and valid_text(line[len(tag):].strip().removeprefix('=>')) for line in lines):
            return f'报告没有说明 {tag}'
    if record['outcome'] == 'ACCEPT' and subject['principle'] == 'GAPS_CLOSED_BY_EVIDENCE':
        known = registered_cases()
        for tag in subject['requires']:
            if not any(known & set(re.findall(r'\w+\.\w+', line[len(tag):])) for line in lines if line.startswith(tag + ' ')):
                return f'{tag} 没有写出当前代码中存在的用例'
    return None


def apply_ai_reviews(base, base_data, current, found):
    """Applies the review records of this candidate under the policy of the trusted base."""
    if not ai_review(base_data):
        return found
    before, after = base_data.get('ai_reviews', []), current.get('ai_reviews', [])
    if not isinstance(after, list):
        return found + [finding('GOV-16', 'ai_reviews 必须是按时间追加的列表', field='ai_reviews')]
    records, extra = after[len(before):], []
    before_clean, clean = sanitized(base_data)[0], sanitized(current)[0]
    for row in found:
        if row['severity'] != 'review':
            continue
        subject = review_subject(row, base, before_clean, clean)
        if not subject:
            row['next'] = '默认恢复可信基线中的内容，把想法登记为提案后继续其他工作，不等待确认；仅在用户已明确要求时保留'
            continue
        row['review'] = subject
        row['next'] = '由 AI 自审，不需要特定人员；证明不了没有放宽就恢复原样'
        mine = [record for record in records if isinstance(record, dict) and record.get('target') == subject['target']]
        if not mine:
            continue
        problem = record_problem(mine[-1], subject, row, base, clean)
        if problem:
            extra.append(finding('GOV-16', f"{subject['target']}：{problem}", task=row['task'], field='ai_reviews'))
        elif mine[-1]['outcome'] == 'RETURN':
            row.update(severity='violation', category='AI_FIXABLE', ai_may_fix=True,
                       next='自审已退回，恢复可信基线中的内容后重跑')
        else:
            row.update(severity='reviewed', next=f"AI 自审 {mine[-1]['id']} 已通过，可随时抽查")
    if any(not isinstance(record, dict) for record in records):
        extra.append(finding('GOV-16', 'ai_reviews 含有不是对象的记录', field='ai_reviews'))
    return found + extra


# ai-review:end


def base_checker(base):
    """Runs the checker of the trusted base on this checkout; returns its result, or None when the base has none."""
    source = git('show', f'{base}:{CHECKER_PATH}')
    if source.returncode != 0:
        return None
    with tempfile.TemporaryDirectory() as directory:
        script = Path(directory) / 'decision_governance.py'
        script.write_text(source.stdout, encoding='utf-8')
        environment = dict(os.environ, SIM_GOVERNANCE_REPO=str(REPO), SIM_GOVERNANCE_TRUSTED=base)
        done = subprocess.run([sys.executable, '-I', str(script), 'check-changes', '--base', base, '--json'],
                              capture_output=True, text=True, cwd=directory, env=environment)
    try:
        return json.loads(done.stdout)
    except ValueError:
        return {'exit_code': 2, 'findings': [finding('AUTH-06', f'可信基线的检查器无法运行：{done.stderr[-300:]}',
                                                     severity='review')]}


def stage_claimed(task, stage):
    """Recognizes explicit stage completion and the corresponding whole-task delivery status."""
    status = task.get('status')
    return (completed((task.get('stage_status') or {}).get(stage)) or status == 'ACCEPTED'
            or stage == 'T3' and status == 'REUSE_HOST_SAMPLE_PRODUCT_OPEN')


def scoped_source_paths(scope, files):
    """Selects changed component source and test files within the trusted permitted scope."""
    prefix = 'telephony_core_service/'
    patterns = [prefix + path + ('*' if path.endswith('/') else '') for path in scope if isinstance(path, str)]
    return sorted(path for path in files if path.startswith(prefix) and not path.startswith(prefix + 'docs/')
                  and Path(path).suffix in PRODUCTION_SUFFIXES
                  and any(fnmatch.fnmatchcase(path, pattern) for pattern in patterns))


def recorded_stage_commit(value):
    """Accepts only an immutable commit in the history of the candidate checkout."""
    return isinstance(value, str) and bool(re.fullmatch('[0-9a-f]{40}', value)) and is_ancestor(value, 'HEAD')


def independent_t4_problem(task, evidence, t3, history_start, paths):
    """Checks a committed T4 report against its author, tested revision and scoped source."""
    review = evidence.get('t4_review_commit')
    report = evidence.get('t4_report')
    if not recorded_stage_commit(review) or review == t3 or not is_ancestor(t3, review):
        return 'T4 复审报告须在被测 T3 提交之后独立提交'
    if (not isinstance(report, str) or '..' in Path(report).parts
            or not report.startswith('docs/') or not report.endswith('.md') or '\\' in report):
        return 'T4 需登记部件 docs/ 内的 Markdown 复审报告'
    name = f'telephony_core_service/{report}'
    adds_report = git('diff-tree', '--no-commit-id', '--name-only', '--no-renames', '-r', review, '--', name)
    entry = git('ls-tree', review, '--', name)
    actual = git('show', f'{review}:{name}')
    reviewer = git('show', '-s', '--format=%ae', review).stdout.strip().casefold()
    required = {f'Task: {task}', f'Reviewed commit: {t3}', f'Reviewer: {reviewer}', 'Result: PASS'}
    if (adds_report.returncode or adds_report.stdout.splitlines() != [name]
            or not entry.stdout.startswith(('100644 blob ', '100755 blob ')) or actual.returncode or not reviewer
            or MACHINE_APPROVER.search(reviewer) or not required <= set(actual.stdout.splitlines())
            or git('diff', '--quiet', review, '--', name).returncode):
        return 'T4 报告须由所登记的复审人提交并保留其任务、被测提交、复审人和通过结果'
    contributors = {git('show', '-s', '--format=%ae', t3).stdout.strip().casefold()}
    if paths:
        history = git('log', '--format=%ae', f'{history_start}..{t3}', '--', *paths)
        if history.returncode:
            return 'T4 无法核对被测实现的提交人'
        contributors.update(email.casefold() for email in history.stdout.splitlines())
    if reviewer in contributors:
        return 'T4 复审人须独立于被测版本及任务实现的提交人'
    return None


def t2_delivery_problem(key, base, t2, t3, production):
    """Validates the T2 snapshot before the task's new T3 delivery."""
    if (not recorded_stage_commit(t2) or not recorded_stage_commit(t3)
            or t2 == t3 or not is_ancestor(t2, t3)):
        return '需登记先于 T3 的独立 T2 提交'
    old_task = (load_at(t2) or {}).get('tasks', {}).get(key, {})
    stage = canonical_text((old_task.get('stage_status') or {}).get('T2') or '')
    captured = stage == 'HOST_EVIDENCE_CAPTURED' or (
        not stage.startswith(NOT_DONE) and bool(DONE_WORDS.search(stage)))
    if not captured:
        return 'T2 提交未记录本任务的刻画结果'
    if production and not is_ancestor(t2, base) and git('diff', '--quiet', base, t2, '--', *production).returncode:
        return 'T2 提交包含相对可信基线的本任务生产改动'
    return None


def scope_matches_commit(commit, paths):
    """Includes new untracked sources when checking the revision named in a stage record."""
    if not paths:
        return True
    diff = git('diff', '--quiet', commit, '--', *paths)
    untracked = git('ls-files', '--others', '--exclude-standard', '--', *paths)
    return diff.returncode == 0 and untracked.returncode == 0 and not untracked.stdout


def stage_delivery_problems(base, trusted, candidate, files):
    """Checks new Host delivery claims without rewriting historical stage records."""
    found = []
    for key, task in candidate['tasks'].items():
        old = trusted['tasks'].get(key)
        if old is None or old.get('task_kind') != 'BUSINESS_MIGRATION':
            continue
        new_t3 = stage_claimed(task, 'T3') and not stage_claimed(old, 'T3')
        new_t4 = stage_claimed(task, 'T4') and not stage_claimed(old, 'T4')
        if not new_t3 and not new_t4:
            continue
        where = f'tasks.{key}.admission.stage_evidence'
        if new_t4 and not stage_claimed(task, 'T3'):
            found.append(finding('GOV-15', f'{key} T4 之前须登记已完成的 T3', task=key, field=where))
            continue
        proof = (task.get('admission') or {}).get('stage_evidence')
        proof = proof if isinstance(proof, dict) else {}
        t2, t3 = proof.get('t2_commit'), proof.get('t3_commit')
        paths = scoped_source_paths(old.get('permitted_scope') or [], files)
        production = [path for path in paths if not path.startswith('telephony_core_service/services/multisim/test/')]
        problem = t2_delivery_problem(key, base, t2, t3, production) if new_t3 else None
        if not problem and not recorded_stage_commit(t3):
            problem = '需登记可核对的 T3 被测提交'
        if not problem and not scope_matches_commit(t3, paths):
            problem = 'T3 被测版本没有包含当前候选的全部任务源码和测试改动'
        if not problem and new_t4:
            history_start = t2 if new_t3 else base
            trusted_proof = (old.get('admission') or {}).get('stage_evidence') or {}
            trusted_t2 = trusted_proof.get('t2_commit') if isinstance(trusted_proof, dict) else None
            if not new_t3 and recorded_stage_commit(trusted_t2) and is_ancestor(trusted_t2, t3):
                history_start = trusted_t2
            problem = independent_t4_problem(key, proof, t3, history_start, paths)
        if problem:
            found.append(finding('GOV-15', f'{key} {problem}', task=key, field=where))
    return found


def check_changes(requested=None, own_rules=False):
    """
    Runs the change check against a trusted base and returns (exit code, base, findings, how the base was chosen).

    Unless own_rules is set, the checker of the base decides. Only when the base has no checker yet does this copy
    decide, and then it says so (AUTH-06).
    """
    base, source = trusted_base(requested)
    if not base:
        return 2, None, [finding('AUTH-07', source, severity='review')], source
    if not own_rules:
        result = base_checker(base)
        if result is not None:
            return result['exit_code'], base, result['findings'], source + '；使用可信基线中的检查器'
    current = json.loads(TASKS.read_text(encoding='utf-8'))
    base_data = load_at(base)
    trusted_policy = bool(base_data and base_data['decision_register'].get('governance'))
    files = changed_files(base)
    found = changes(base_data, current, files, policy_trusted=trusted_policy)
    if base_data:
        found += legacy_append_check(base, base_data, current, files)
        found += stage_delivery_problems(base, base_data, current, files)
    if not own_rules and not base_checker_available(base):
        found.insert(0, finding('AUTH-06', '可信基线中没有检查器，本次由候选版本检查', severity='review'))
    if base_data:
        found = apply_ai_reviews(base, base_data, current, found)
    found += [row for row in consistency(current) if row['severity'] == 'violation']
    return exit_code(found), base, found, source


def base_checker_available(base):
    return git('cat-file', '-e', f'{base}:{CHECKER_PATH}').returncode == 0


def admission(task_id, data, trusted=None):
    """Returns (violations, open items) that the decision register adds to the delivery check of one task."""
    violations = [row for row in consistency(data)
                  if row['severity'] == 'violation' and row['task'] in (None, task_id)]
    data = sanitized(data)[0]
    trusted = sanitized(trusted)[0] if trusted is not None else None
    if task_id not in data['tasks']:
        return violations, [f'{task_id} 不是可读的任务']
    open_items = []
    excluded = ((data['tasks'][task_id].get('admission') or {}).get('decision_exclusions') or {})
    violations += log_changes(trusted, data) if trusted else []
    _, latest = risk_log(data)
    open_items += [f'AI_EVIDENCE {task_id} {key} 需补当前版本风险记录和验证报告'
                   for key in risk_gaps(data, task_id, latest)]
    waiting = dict(pending_items(data, task_id))
    for key, row in waiting.items():
        if delegated(data, key) and same_authority(data, trusted, key):
            continue
        if set(row.get('blocked_stages', DEFAULT_STAGES)) & {'T3', 'T4'}:
            if row['handling'] == 'NEEDS_TEST' and trusted and (
                    trusted['decision_register']['items'].get(key, {}).get('handling') == 'NEEDS_TEST'):
                open_items.append(f"AI_EVIDENCE {task_id} {key} 先补 T2 取证  {row['title']}")
                continue
            note = '（已排除该分支，排除说明须经评审）' if key in excluded else ''
            open_items.append(f"{key} {row['title']}：{decision_state(row)}，阻塞 {row['blocks']}，"
                              f"等{row['decider_role']}{note}")
    if trusted is not None:
        # A ruling written by the change under review does not close what the trusted base still waits for.
        for key, row in pending_items(trusted, task_id):
            if key not in waiting and set(row.get('blocked_stages', DEFAULT_STAGES)) & {'T3', 'T4'}:
                open_items.append(f'{key} 在可信基线中仍待裁决，本次写入的结论尚未生效，等{row["decider_role"]}')
        register = data['decision_register']
        scope = {key: row.get('scope_tasks') or [] for key, row in register.get('formal_decisions', {}).items()}
        scope.update({key: row.get('tasks') or [] for key, row in register['items'].items()})
        unverified = approved_keys(data) - effective_approvals(data, trusted)
        open_items += [f'{key}: 批准记录不在可信基线中，尚未生效' for key in sorted(unverified)
                       if task_id in scope.get(key, []) or 'ALL' in scope.get(key, [])]
    return violations, open_items


def exit_code(found):
    """Maps findings to the shared exit codes. A change accepted by an AI self review stays listed but passes."""
    if any(row['severity'] == 'violation' for row in found):
        return 1
    return 2 if any(row['severity'] != 'reviewed' for row in found) else 0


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
        states = [f'{title}：{row[name]}' for name, title in (('current', '当前'), ('expected', '期望'))
                  if row[name] is not None]
        if states:
            lines.append('  ' + '；'.join(states))
        if row['basis']:
            lines.append(f"  依据：{row['basis']}")
        if row.get('review'):
            lines.append(f"  处理：{row['next']}；检查角度：{row['human_role']}")
        else:
            lines.append(f"  处理：{row['next']}；AI {'可以' if row['ai_may_fix'] else '不能'}自行修正"
                         + (f"；人工角色：{row['human_role']}" if row['human_role'] else ''))
        lines += [f'    {index}. {step}' for index, step in enumerate(row['steps'], 1)]
        if row.get('review'):
            subject = row['review']
            lines.append(f"  AI 自审：原则 {subject['principle']}；目标 {subject['target']}；摘要 {subject['digest']}")
            lines.append(f"    {subject['problem']}，默认恢复原样" if subject['problem']
                         else '    报告须逐项说明：' + '；'.join(subject['requires']))
        lines.append(f"  重新验证（在 telephony_core_service/ 下）：{row['rerun']}")
    return '\n'.join(lines)


def report(command, found, **extra):
    """Returns the machine-readable result that CI and AI tools consume."""
    code = exit_code(found)
    # Exit 2 stops nobody by itself: the status tells whether an AI session can close every item.
    own = all(row.get('review') for row in found if row['severity'] == 'review')
    status = ['PASS', 'FAIL', 'NEEDS_SELF_REVIEW' if own else 'NEEDS_HUMAN'][code]
    return {'format': FORMAT, 'command': command, 'status': status, 'exit_code': code,
            **extra, 'findings': found}


def decision_card(ident, data, trusted=None):
    """Renders one decision with its state, blocked scope, options and the actions allowed while it is open."""
    ident = normalize(ident)
    known = catalogue(data)
    if ident not in known:
        return None
    kind, state, row = known[ident]
    governance = data['decision_register'].get('governance', {})
    kinds = {'formal': '正式批准', 'item': '登记事项', 'historical': '历史提案（未批准）'}
    lines = [f"{ident} {row.get('title', '')}", f'类别：{kinds[kind]}；状态：{state}']
    if state == 'APPROVED' and trusted is not None:
        effective = ident in effective_approvals(data, trusted)
        lines.append('生效：' + ('已在可信基线中' if effective else '否，批准记录不在可信基线中，不能作为依据'))
    if kind == 'formal':
        approval = row.get('approval') or {}
        tasks = '全部任务' if 'ALL' in (row.get('scope_tasks') or []) else '、'.join(row.get('scope_tasks') or [])
        lines += [f"原文：{row.get('source')}", f'适用任务：{tasks}',
                  f"批准信息：日期 {approval.get('approved_on') or '原记录未写'}，基线 {approval.get('baseline') or '原记录未写'}，"
                  f"批准人 {approval.get('approver_role') or '原记录未写'}"]
        return '\n'.join(lines)
    if kind == 'historical':
        lines.append(f"处置：{row.get('disposition')}。{row.get('recommendation')}")
        lines += [f"  - {item['behavior']}：{item['category']}，对应 {'、'.join(item['maps_to']) or '无'}，"
                  f"阻塞 {item['blocks']}" + (f"；依据 {item['basis']}" if item.get('basis') else '')
                  for item in row.get('behaviors', [])]
        lines.append('不能作为任何实现或兼容声明的依据。')
        return '\n'.join(lines)
    if state == 'APPROVED':
        resolution = resolution_of(row)
        if trusted is None:
            lines.append('生效：未核实可信基线，不可据此放行')
        lines += [f"任务：{'、'.join(row['tasks'])}", f"登记结论：{resolution.get('decision')}",
                  f"依据：{(resolution.get('approval') or {}).get('record')}",
                  '仍须核实任务准入、兼容性和产品证据。']
        return '\n'.join(lines)
    policy = route(data, ident)
    active = same_authority(data, trusted, ident)
    autonomous = active and delegated(data, ident)
    if autonomous:
        lines[1] = f"当前执行：{policy['mode']} · 限定范围内可自主处理，无须逐项裁决"
    if policy:
        lines += [f"分流 {policy['mode']} · " + ('可信基线已包含' if active else '未核实授权，不能按候选放行'),
                  f"适用范围：{policy['scope']}", f"反例或保留事项：{policy['counterexample']}"]
        if evidence_tags(data, ident):
            lines.append('报告逐项记录实测结果与用例  ' + ' '.join(evidence_tags(data, ident)))
        if autonomous:
            lines += ['保留工程评审。' if policy['mode'] == 'ENGINEERING' else '业务交付须登记风险并验证。',
                      f'以下仅供追溯，原始登记状态为 {state}，不能据此扩大授权。']
    stages = row.get('blocked_stages', DEFAULT_STAGES)
    question, scope, owner = ('原问题', '原登记范围', '超出范围时联系') if autonomous else ('待决', '阻塞', '裁决人')
    tasks = '、'.join(row.get('tasks') or []) or ('已领取的业务任务 T2' if autonomous and ident == 'LD-28' else '无')
    lines += [f"任务：{tasks}", f"问题：{row.get('finding')}",
              f"{question}：{row.get('question')}", f"{scope}：{row.get('blocks')}（阶段 {'、'.join(stages) or '无'}）",
              f"{owner}：{row.get('decider_role')}",
              ('建议（未批准）：' if row.get('handling') in PENDING else '处理：') + str(row.get('recommendation'))]
    for name, title in (('evidence', '证据'), ('target_status', 'Target 现状')):
        value = row.get(name)
        if value:
            lines += [f'{title}：'] + ([f'  - {text}' for text in value] if isinstance(value, list) else [f'  {value}'])
    if row.get('options'):
        lines += ['可选方案：'] + [f'  {key}. {text}' for key, text in row['options'].items()]
    if state in ('AWAITING_DECISION', 'EVIDENCE_NEEDED') and stages and not autonomous:
        lines += ['裁决前允许：'] + [f'  - {text}' for text in governance.get('allowed_while_pending', [])]
        lines += ['裁决前禁止：'] + [f'  - {text}' for text in governance.get('forbidden_while_pending', [])]
    related = [key for key, item in data['decision_register'].get('historical_proposals', {}).items()
               if not key.startswith('_') and any(ident in entry['maps_to'] for entry in item.get('behaviors', []))]
    if related:
        lines.append(f"相关历史提案（未批准）：{'、'.join(related)}")
    return '\n'.join(lines)


def main():
    """Entry for CI and for the trusted copy started by check_changes."""
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n', 1)[0])
    parser.add_argument('command', choices=['check-changes', 'check-decisions'])
    parser.add_argument('--base', help='trusted base commit (default: merge base with origin/main)')
    parser.add_argument('--json', action='store_true')
    args = parser.parse_args()
    if args.command == 'check-decisions':
        found = consistency(json.loads(TASKS.read_text(encoding='utf-8')))
        result = report('check-decisions', found)
        header = f"decision consistency: {result['status']} ({len(found)} findings)"
    else:
        # The trusted copy decides with its own rules; it never delegates again.
        trusted = bool(os.environ.get('SIM_GOVERNANCE_TRUSTED'))
        _, base, found, source = check_changes(args.base, own_rules=trusted)
        result = report('check-changes', found, base=base, base_source=source)
        header = f"authority changes against {base or '无可信基线'}（{source}）: {result['status']}"
    print(json.dumps(result, ensure_ascii=False, indent=2) if args.json else render(result['findings'], header))
    return result['exit_code']


if __name__ == '__main__':
    sys.exit(main())
