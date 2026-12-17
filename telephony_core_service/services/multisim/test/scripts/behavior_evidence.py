#!/usr/bin/env python3
"""
Checks that every compatibility claim of the migration ledger is backed by an executed comparison.

check   verifies the ledger against sources, scenarios, decisions and the retained record (integrity gate).
record  retains the facts of dual-backend reports that were produced from a clean commit.
admit   decides whether one task may claim Legacy compatibility on the current commit.

Exit codes: 0 satisfied, 1 a claim is false or a comparison failed, 2 evidence or a decision is still missing.
"""
import argparse
import hashlib
import json
import re
import subprocess
from functools import lru_cache
from pathlib import Path

from _paths import CORE, REPO, TEST
from backend_selector import capabilities
from behavior_trace import approved_decisions, load_trace

TASKS = CORE / 'docs/SIM_Migration_Tasks.json'
RECORD = TEST / 'docs/evidence/behavior_compatibility/record.json'
FORMAT = 'behavior_evidence/1'
REQUIRED = ('behavior_id', 'task_id', 'scenario_id', 'verification_mode', 'legacy_entry', 'observable_effects',
            'evidence_status', 'coverage_boundary', 'human_review')
KEYS = REQUIRED + ('target_entry', 'target_trigger', 'approved_decision', 'open_decision', 'evidence_commit',
                   'mutations', 'historical_defects')
# The verification mode is the claim. The evidence status is what has actually been executed.
ALLOWED = {
    'LEGACY_COMPATIBLE': {'BOTH_PASS', 'TARGET_NOT_IMPLEMENTED', 'FAIL', 'NOT_RUN'},
    'APPROVED_DIFFERENCE': {'BOTH_PASS', 'TARGET_NOT_IMPLEMENTED', 'FAIL', 'NOT_RUN'},
    'DECISION_PENDING': {'DECISION_OPEN', 'NOT_RUN'},
}
EXECUTED = {'BOTH_PASS', 'TARGET_NOT_IMPLEMENTED', 'DECISION_OPEN', 'FAIL'}
MANUAL_SCOPE = ('A person still has to judge whether the listed behaviors are complete and whether the observed '
                'effects cover the business risk.')


def load_tasks():
    return json.loads(TASKS.read_text())


def rows_of(data):
    """Lists the compatibility rows of every behavior fact."""
    return [dict(row, fact_id=key) for key, fact in data['behavior_facts'].items()
            for row in fact.get('compatibility_evidence', [])]


def git(*args):
    return subprocess.run(['git', *args], cwd=REPO, capture_output=True, text=True)


def is_ancestor(commit):
    return bool(re.fullmatch(r'[0-9a-f]{40}', commit or '')) and \
        git('merge-base', '--is-ancestor', commit, 'HEAD').returncode == 0


@lru_cache(maxsize=None)
def source_text(path):
    return path.read_text(errors='replace')


def entry_problem(entry):
    """Returns why 'path#Class::Method' does not name a definition of the current source."""
    name, _, symbol = (entry or '').partition('#')
    path = CORE / name
    if not symbol or not path.is_file():
        return f'{entry} is not a file and symbol of the component'
    owner, _, method = symbol.rpartition('::')
    text = source_text(path)
    if re.search(r'\b' + re.escape(symbol) + r'\s*\(', text):
        return None
    inline = owner and re.search(r'\b(class|struct)\s+' + re.escape(owner) + r'\b', text) and \
        re.search(r'\b' + re.escape(method) + r'\s*\(', text)
    return None if inline else f'{symbol} is not defined in {name}'


@lru_cache(maxsize=None)
def registered_tests():
    """Lists the GoogleTest names that the current build compiles."""
    names = set()
    for path in (TEST / 'cases').rglob('*.cpp'):
        if path.relative_to(TEST / 'cases').parts[0] != 'historical':
            names |= {'.'.join(pair) for pair in re.findall(r'^TEST(?:_F)?\(\s*(\w+)\s*,\s*(\w+)\s*\)',
                                                           source_text(path), re.M)}
    return names


@lru_cache(maxsize=None)
def target_sources(pattern):
    """Lists production files of a component pattern; test code never counts as a Target."""
    return [path for path in sorted(CORE.glob(pattern)) if path.is_file() and not path.is_relative_to(TEST)]


def triggered(row, data):
    """
    Returns why a missing Target implementation can no longer be claimed.

    A trigger is 'pattern#Symbol' for a named entry, or 'directory/pattern' for a planned source. A source in a
    planned directory that no row names ends the exemption of every row of that directory, whatever its name is.
    """
    triggers = {item for other in rows_of(data) for item in other.get('target_trigger') or [] if '#' not in item}
    for trigger in row.get('target_trigger') or []:
        pattern, _, symbol = trigger.partition('#')
        if symbol:
            use = re.compile(r'\b' + re.escape(symbol) + r'\s*\(')
            hit = next((path for path in target_sources(pattern) if use.search(source_text(path))), None)
        else:
            directory = pattern.rpartition('/')[0]
            named = {path for item in triggers for path in target_sources(item)}
            hit = next((path for path in target_sources(directory + '/*.cpp')
                        if path in target_sources(pattern) or path not in named), None)
        if hit:
            return f'{hit.relative_to(CORE)} provides a Target implementation'
    task = data['tasks'][row['task_id']]
    if task['status'] in ('REUSE_HOST_SAMPLE_PRODUCT_OPEN', 'ACCEPTED'):
        return f"task status is {task['status']}"
    if task.get('suggested_target_case') in registered_tests():
        return f"{task['suggested_target_case']} exists"
    return None


def row_problems(row, data, scenarios, approved):
    """Checks one claim without looking at its execution record."""
    found = [f'{key} is missing' for key in REQUIRED if not row.get(key)]
    found += [f'{key} is not defined for evidence rows' for key in row if key not in KEYS + ('fact_id',)]
    if found:
        return found
    task, status, mode = data['tasks'].get(row['task_id']), row['evidence_status'], row['verification_mode']
    if not task or row['fact_id'] not in task.get('sim_ids', []):
        return [f"{row['task_id']} is not a task of {row['fact_id']}"]
    if status not in ALLOWED.get(mode, ()):
        found.append(f'status {status} does not fit the claim {mode}')
    for key in ('legacy_entry', 'target_entry'):
        problem = entry_problem(row[key]) if row.get(key) else None
        found += [f'{key}: {problem}'] if problem else []
    scenario = scenarios.get(row['scenario_id'])
    if not scenario:
        return found + [f"scenario {row['scenario_id']} is not registered"]
    tests = {side: scenario[side].get('test') for side in ('legacy', 'target')}
    found += [f'{side} case {name} does not exist' for side, name in tests.items()
              if name and name not in registered_tests()]
    if not tests['legacy']:
        found.append('a Legacy compatibility claim needs an executed Legacy case')
    implementation = scenario.get('implementation')
    if status == 'BOTH_PASS':
        if not row.get('target_entry') or not tests['target'] or scenario['target'].get('host') != 'SUPPORTED' or \
                scenario['differential'] != 'SUPPORTED' or implementation:
            found.append('BOTH_PASS needs a production Target entry and an enabled dual comparison')
    if status == 'TARGET_NOT_IMPLEMENTED':
        if implementation != status or tests['target'] or row.get('target_entry'):
            found.append('TARGET_NOT_IMPLEMENTED differs from the scenario registration')
        if not row.get('target_trigger'):
            found.append('TARGET_NOT_IMPLEMENTED needs a target_trigger that ends the exemption')
        reason = triggered(row, data)
        if reason:
            found.append(f'{reason}; connect the Target to {row["scenario_id"]} and run both backends')
    if status != 'NOT_RUN' and (status == 'DECISION_OPEN') != (implementation == 'DECISION_OPEN'):
        found.append('the open decision differs from the scenario registration')
    decisions = data['decision_register']['items']
    if mode == 'DECISION_PENDING':
        entry = decisions.get(row.get('open_decision'), {})
        if entry.get('handling') != 'DECISION_REQUIRED':
            found.append(f"open_decision {row.get('open_decision')} is not an undecided register entry")
    elif row.get('open_decision'):
        found.append('a compatibility claim cannot rest on an open decision')
    if mode == 'APPROVED_DIFFERENCE' and row.get('approved_decision') not in approved:
        found.append(f"decision {row.get('approved_decision')} is not approved")
    if mode != 'APPROVED_DIFFERENCE' and row.get('approved_decision'):
        found.append('approved_decision needs the claim APPROVED_DIFFERENCE')
    unapproved = set(scenario.get('approved_rows', {}).values()) - approved
    found += [f'scenario exempts rows with unapproved decisions {sorted(unapproved)}'] if unapproved else []
    return found


def record_problems(row, record):
    """Checks that the retained execution supports the registered status."""
    status, commit = row['evidence_status'], row.get('evidence_commit')
    if status == 'NOT_RUN':
        return ['NOT_RUN cannot name an evidence commit'] if commit else []
    facts = record['commits'].get(commit, {}).get(row['scenario_id'])
    if not facts:
        return [f'no execution of {row["scenario_id"]} is recorded for commit {commit}']
    if not is_ancestor(commit):
        return [f'evidence commit {commit} is not part of the current history']
    if facts['verdict'] != status:
        return [f"the recorded execution says {facts['verdict']}, not {status}"]
    return []


def migration_problems(data, rows):
    """Keeps the list of tasks without rows shrinking and bound to its baseline."""
    plan = data['legacy_evidence_review'].get('compatibility_evidence_migration')
    if not plan:
        return ['compatibility_evidence_migration is missing']
    content = git('show', plan['baseline_commit'] + ':' + TASKS.relative_to(REPO).as_posix())
    if content.returncode:
        return [f"baseline commit {plan['baseline_commit']} is not available; fetch the full main history"]
    before = json.loads(content.stdout)['tasks']
    pending, covered = plan['pending_tasks'], {row['task_id'] for row in rows}
    found = [f'{key}: task has evidence rows and must leave pending_tasks' for key in pending if key in covered]
    found += [f'{key}: new tasks cannot join pending_tasks' for key in pending if key not in before]
    for key, task in data['tasks'].items():
        if not task.get('sim_ids') or key in covered:
            continue
        if key not in pending:
            found.append(f'{key}: task has neither evidence rows nor a migration entry')
        elif key in before and any(task.get(name) != before[key].get(name) for name in ('status', 'stage_status')):
            found.append(f'{key}: progress since the baseline needs evidence rows')
    return found


def requirement_problems(data, rows):
    """Checks that every behavior a task requires has exactly one row, and the reverse."""
    found = []
    by_task = {}
    for row in rows:
        by_task.setdefault(row.get('task_id'), []).append(row.get('behavior_id'))
    names = [row.get('behavior_id') for row in rows]
    found += [f'{name}: behavior is registered more than once' for name in sorted(set(filter(None, names)))
              if names.count(name) > 1]
    for key, task in data['tasks'].items():
        required = (task.get('compatibility_testing') or {}).get('required_behaviors', [])
        missing = sorted(set(required) - set(by_task.get(key, [])))
        extra = sorted(set(filter(None, by_task.get(key, []))) - set(required))
        found += [f'{key}: required behavior {name} has no evidence row' for name in missing]
        found += [f'{key}: {name} is not listed in required_behaviors' for name in extra]
    return found


def problems(data, scenarios=None, record=None, approved=None):
    """Returns every claim that its evidence does not support."""
    scenarios = {row['id']: row for row in (capabilities() if scenarios is None else scenarios)}
    record = json.loads(RECORD.read_text()) if record is None else record
    approved = approved_decisions() if approved is None else approved
    proofs = {name: {row['id'] for row in json.loads((TEST / 'config' / file).read_text())[key]}
              for name, file, key in (('mutations', 'behavior_mutations.json', 'variants'),
                                      ('historical_defects', 'historical_defects.json', 'defects'))}
    rows, found = rows_of(data), []
    for row in rows:
        own = row_problems(row, data, scenarios, approved)
        own += [] if own else record_problems(row, record)
        for name, known in proofs.items():
            own += [f'{name} names unknown {item}' for item in row.get(name, []) if item not in known]
        if row.get('evidence_status') in ('BOTH_PASS', 'TARGET_NOT_IMPLEMENTED') and not row.get('mutations'):
            own.append('no behavior variant proves that the scenario detects wrong code')
        found += [f"{row.get('behavior_id')}: {text}" for text in own]
    claimed = {row.get('scenario_id') for row in rows}
    found += [f'{key}: scenario records behavior rows but no task claims them' for key, row in scenarios.items()
              if row.get('observation') == 'behavior_trace' and key not in claimed]
    return found + requirement_problems(data, rows) + migration_problems(data, rows)


def stale(rows):
    """Lists rows whose production entry changed after the recorded execution."""
    result = []
    for row in rows:
        files = [(CORE / row[key].partition('#')[0]).relative_to(REPO).as_posix()
                 for key in ('legacy_entry', 'target_entry') if row.get(key)]
        if row.get('evidence_commit') and git('diff', '--quiet', row['evidence_commit'], '--', *files).returncode:
            result.append(row['behavior_id'])
    return result


def verdict(scenario, report):
    """Derives from one report what the execution of a scenario proves."""
    cases = {side: next((case for case in (report.get('backend_reports') or {}).get(side, {}).get('cases', [])
                         if scenario[side].get('test') and case['id'] == scenario[side]['test']), None)
             for side in ('legacy', 'target')}
    facts = {}
    for side, case in cases.items():
        if not case:
            continue
        trace = load_trace(case) if case['status'] in ('PASS', 'FAIL') else None
        facts[side] = {'case': case['id'], 'status': case['status']}
        if trace:
            outputs = json.dumps([[row['id'], row['input'], row['output']] for row in trace['rows']])
            facts[side].update(rows=len(trace['rows']), outputs_sha256=hashlib.sha256(outputs.encode()).hexdigest())
    passed = {side: bool(case) and case['status'] == 'PASS' for side, case in cases.items()}
    differential = report.get('differential') or {}
    touched = [key for key in ('differences', 'oracle_differences') for row in differential.get(key, [])
               if row.get('scenario') == scenario['id'] and not row.get('missing')]
    unresolved = any(row.get('scenario') == scenario['id'] for row in differential.get('open_differences', []))
    if not cases['legacy'] or (scenario['target'].get('test') and not cases['target']):
        facts['verdict'] = 'NOT_RUN'
    elif touched or not passed['legacy'] or (cases['target'] and not passed['target']):
        facts['verdict'] = 'FAIL'
    elif scenario.get('implementation'):
        facts['verdict'] = scenario['implementation']
    elif unresolved:
        facts['verdict'] = 'DECISION_OPEN'
    elif scenario['id'] in differential.get('scenarios', []):
        facts['verdict'] = 'BOTH_PASS'
    else:
        facts['verdict'] = 'NOT_RUN'
    return facts


def verified_report(path):
    """Loads a report that describes one committed source state."""
    report = json.loads(path.read_text())
    if not is_ancestor(report.get('head')):
        raise ValueError(f"{path}: commit {report.get('head')} is not part of the current history")
    if report.get('uncommitted_files') != []:
        raise ValueError(f'{path}: the report was not produced from a clean commit')
    return report


def record_reports(paths, data, previous=None):
    """Adds the executed facts of the claimed scenarios and keeps the older facts that a row still names."""
    scenarios = {row['id']: row for row in capabilities()}
    commits = {}
    for row in rows_of(data):
        kept = ((previous or {}).get('commits', {}).get(row.get('evidence_commit')) or {}).get(row['scenario_id'])
        if kept:
            commits.setdefault(row['evidence_commit'], {})[row['scenario_id']] = kept
    for path in paths:
        report = verified_report(path)
        for name in sorted({row['scenario_id'] for row in rows_of(data)} & set(scenarios)):
            facts = verdict(scenarios[name], report)
            if facts['verdict'] != 'NOT_RUN':
                commits.setdefault(report['head'], {})[name] = facts
    return {'format': FORMAT, 'command': 'behavior_evidence.py record',
            'purpose': 'Executed facts that support compatibility_evidence rows of SIM_Migration_Tasks.json.',
            'commits': commits}


def admit(task_id, paths, data):
    """Returns the admission status of one task and every reason that blocks it."""
    failed, open_items = list(problems(data)), []
    task = data['tasks'][task_id]
    plan = task.get('compatibility_testing') or {}
    rows = [row for row in rows_of(data) if row['task_id'] == task_id]
    if not rows:
        open_items.append('the task has no compatibility evidence')
    head = git('rev-parse', 'HEAD').stdout.strip()
    reports = [verified_report(path) for path in paths]
    failed += [f"{path}: the report belongs to {report['head']}, not to {head}"
               for path, report in zip(paths, reports) if report['head'] != head]
    scenarios = {row['id']: row for row in capabilities()}
    for row in rows:
        states = {verdict(scenarios[row['scenario_id']], report)['verdict'] for report in reports} - {'NOT_RUN'}
        if 'FAIL' in states:
            failed.append(f"{row['behavior_id']}: the comparison failed")
        elif states != {'BOTH_PASS'}:
            open_items.append(f"{row['behavior_id']}: {'/'.join(sorted(states)) or 'NOT_RUN'}")
    open_items += [f'missing evidence: {text}' for text in plan.get('missing_evidence', [])]
    return {'format': 'behavior_admission/1', 'task': task_id, 'head': head,
            'status': 'FAIL' if failed else 'BLOCKED' if open_items else 'PASS',
            'violations': failed, 'open_items': open_items, 'human_review': MANUAL_SCOPE}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('action', choices=['check', 'record', 'admit'], nargs='?', default='check')
    parser.add_argument('--report', type=Path, action='append', default=[], help='result.json of a dual-backend run')
    parser.add_argument('--task', help='Task to admit')
    args = parser.parse_args()
    data = load_tasks()
    if args.action == 'record':
        if not args.report:
            parser.error('record needs at least one --report')
        RECORD.parent.mkdir(parents=True, exist_ok=True)
        previous = json.loads(RECORD.read_text()) if RECORD.is_file() else None
        RECORD.write_text(json.dumps(record_reports(args.report, data, previous), ensure_ascii=False, indent=2) + '\n')
        print(f'Recorded {RECORD.relative_to(REPO)}')
        return 0
    if args.action == 'admit':
        if args.task not in data['tasks']:
            parser.error('admit needs a registered --task')
        result = admit(args.task, args.report, data)
        print(json.dumps(result, ensure_ascii=False, indent=2))
        return {'PASS': 0, 'FAIL': 1, 'BLOCKED': 2}[result['status']]
    found = problems(data)
    for text in found:
        print('behavior evidence: ' + text)
    if found:
        return 1
    rows = rows_of(data)
    counts = {state: sum(row['evidence_status'] == state for row in rows)
              for state in sorted({row['evidence_status'] for row in rows})}
    print(f'behavior evidence: PASS ({len(rows)} rows; {counts})')
    old = stale(rows)
    if old:
        print(f'behavior evidence: entries changed after the recorded run, run both again: {", ".join(old)}')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
