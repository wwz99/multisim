#!/usr/bin/env python3
"""
Checks that every compatibility claim of the migration ledger is backed by an executed comparison.

check   verifies the ledger against sources, scenarios, decisions and the retained record (integrity gate).
record  retains the facts of dual-backend, replay and mutation reports that were produced from a clean commit.
admit   decides whether one task may claim Legacy compatibility on the current source.

Exit codes: 0 satisfied, 1 a claim is false or a comparison failed, 2 evidence or a decision is still missing.
"""
import argparse
import hashlib
import json
import re
import subprocess
import sys
from functools import lru_cache
from pathlib import Path

from _paths import CORE, REPO, TEST
from backend_selector import capabilities
from behavior_trace import approved_decisions, collection_errors, cpp_bodies, cpp_code, load_trace, row_source_errors
import decision_governance as governance
import delivery_rules as rules

TASKS = CORE / 'docs/SIM_Migration_Tasks.json'
RECORD = TEST / 'docs/evidence/behavior_compatibility/record.json'
FORMAT = 'behavior_evidence/1'
PROOF_FORMAT = 'behavior_guardrail/1'
# Tasks of this commit predate the register. A new or progressed task cannot be added to their list.
BASELINE = '68d3824097b15f6265f06521cf726e0571862a37'
# Changes below these paths cannot alter an executed result.
BOOKKEEPING = ('telephony_core_service/docs/', 'telephony_core_service/services/multisim/test/docs/')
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
DETECTED = {'DETECTED', 'OPEN_DIFFERENCE_DETECTED'}
COMPLETED = ('REUSE_HOST_SAMPLE_PRODUCT_OPEN', 'ACCEPTED')
# Every other T3 text reports an implementation.
UNIMPLEMENTED = ('AWAIT', 'NOT_STARTED', 'NOT_RUN')
# A later change of these row fields can only make the claim weaker; see removal_problems.
CLAIM = ('task_id', 'scenario_id', 'verification_mode')
MANUAL_SCOPE = ('A person still has to judge whether the listed behaviors are complete and whether the observed '
                'effects cover the business risk.')


def load_tasks():
    """Reads the ledger together with the progress that accepted review receipts prove."""
    return rules.with_deliveries(json.loads(TASKS.read_text()), rules.read_deliveries(TASKS.with_name('deliveries')))


def delivered(task):
    """Returns (stages, whether the card is complete) as the accepted receipts state it."""
    state = task.get('_delivery') or {}
    stages = set(state.get('stages', []))
    return stages & {'T3', 'T4'}, 'T4' in stages or state.get('scope') in ('COMPONENT', 'HOST')


def rows_of(data):
    """Lists the compatibility rows of every behavior fact."""
    return [dict(row, fact_id=key) for key, fact in data['behavior_facts'].items()
            for row in fact.get('compatibility_evidence', [])]


def git(*args):
    return subprocess.run(['git', *args], cwd=REPO, capture_output=True, text=True)


def is_ancestor(commit):
    return bool(re.fullmatch(r'[0-9a-f]{40}', commit or '')) and \
        git('merge-base', '--is-ancestor', commit, 'HEAD').returncode == 0


def only_bookkeeping_since(commit):
    """Reports whether HEAD differs from a tested commit only in documents and records."""
    names = git('diff', '--name-only', '-z', '--no-renames', commit, 'HEAD')
    return names.returncode == 0 and all(name.startswith(BOOKKEEPING) for name in names.stdout.split('\0') if name)


@lru_cache(maxsize=None)
def proof_manifests():
    """Returns the registered code variants and historical defects by ID."""
    return {name: {row['id']: row for row in json.loads((TEST / 'config' / file).read_text())[key]}
            for name, file, key in (('mutations', 'behavior_mutations.json', 'variants'),
                                    ('historical_defects', 'historical_defects.json', 'defects'))}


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
    body = r'\s*\([^;{}]*\)[^;{}]*\{'
    # An out-of-class definition starts at the line start; a call is indented inside a body.
    if re.search(r'^[^\s#/][^;{}()\n]*\b' + re.escape(symbol) + body + '|^' + re.escape(symbol) + body, text, re.M):
        return None
    inline = owner and re.search(r'\b(class|struct)\s+' + re.escape(owner) + r'\b[^;]*\{', text) and \
        re.search(r'\b' + re.escape(method) + body, text)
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

    A trigger is 'pattern#Symbol' for an entry, where * in Symbol stands for any part of an identifier, or
    'directory/pattern' for a planned source. A source in a planned directory that no row names ends the
    exemption of every row of that directory, whatever its name is.
    """
    triggers = {item for other in rows_of(data) for item in other.get('target_trigger') or [] if '#' not in item}
    for trigger in row.get('target_trigger') or []:
        pattern, _, symbol = trigger.partition('#')
        if symbol:
            use = re.compile(r'\b' + re.escape(symbol).replace(r'\*', r'\w*') + r'\s*\(',
                             re.I if '*' in symbol else 0)
            hit = next((path for path in target_sources(pattern) if use.search(source_text(path))), None)
        else:
            directory = pattern.rpartition('/')[0]
            named = {path for item in triggers for path in target_sources(item)}
            hit = next((path for path in target_sources(directory + '/*')
                        if path in target_sources(pattern) or path not in named), None)
        if hit:
            return f'{hit.relative_to(CORE)} provides a Target implementation'
    case = data['tasks'][row['task_id']].get('suggested_target_case')
    return f'{case} exists' if case in registered_tests() else None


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
    if not scenario.get('row_sources'):
        found.append('missing reviewed row sources for ' + scenario['id'])
    for side in ('legacy', 'target'):
        if scenario.get('checked_outputs') and not scenario.get('collection_checks', {}).get(side):
            found.append(f'missing {side} collection checks for {scenario["id"]}')
        for error in collection_errors(scenario, side):
            found.append(f"{side} {error['row']}: {error['reason']}")
    if scenario.get('observation') != 'behavior_trace':
        found.append(f"scenario {row['scenario_id']} does not record behavior rows")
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
    if not tests['target']:
        if not row.get('target_trigger') and mode != 'DECISION_PENDING':
            found.append('a behavior without a Target case needs a target_trigger that ends the exemption')
        reason = triggered(row, data)
        if reason:
            found.append(f'{reason}; connect the Target to {row["scenario_id"]} and run both backends')
    if status == 'FAIL':
        found.append('the two backends differ; correct the Target before the change is delivered')
    if status != 'NOT_RUN' and (status == 'DECISION_OPEN') != (implementation == 'DECISION_OPEN'):
        found.append('the open decision differs from the scenario registration')
    decisions = data['decision_register']['items']
    if mode == 'DECISION_PENDING':
        entry = decisions.get(row.get('open_decision'), {})
        if entry.get('handling') != 'DECISION_REQUIRED':
            found.append(f"open_decision {row.get('open_decision')} is not an undecided register entry")
        elif row['task_id'] not in entry.get('tasks', []):
            found.append(f"open_decision {row['open_decision']} does not concern {row['task_id']}")
    elif row.get('open_decision'):
        found.append('a compatibility claim cannot rest on an open decision')
    if mode == 'APPROVED_DIFFERENCE' and row.get('approved_decision') not in approved:
        found.append(f"decision {row.get('approved_decision')} is not approved")
    elif mode == 'APPROVED_DIFFERENCE' and row['approved_decision'] not in json.dumps(
            [task.get('behavior_contracts'), task.get('acceptance_assertions')], ensure_ascii=False):
        found.append(f"decision {row['approved_decision']} is not a contract of {row['task_id']}")
    if mode != 'APPROVED_DIFFERENCE' and row.get('approved_decision'):
        found.append('approved_decision needs the claim APPROVED_DIFFERENCE')
    used = set(scenario.get('approved_rows', {}).values())
    found += [f'scenario exempts rows with unapproved decisions {sorted(used - approved)}'] if used - approved else []
    if used - {row.get('approved_decision')}:
        found.append(f'scenario exempts rows with {sorted(used)}, but the claim does not name that decision')
    return found


def production_calls(origin, destination):
    """Validate a declared synchronous hop against the caller body, not the entire translation unit."""
    path, _, symbol = origin.partition('#')
    method = destination.partition('#')[2].split('::')[-1]
    return not entry_problem(origin) and any(re.search(r'\b' + re.escape(method) + r'\s*\(', body)
        for _, body in cpp_bodies(source_text(CORE / path), symbol))


def linked_site(scope, variant, site):
    """Follow a production call path or a separately driven response/timeout in the same test."""
    path = scope.get('paths', {}).get(variant['id'], {})
    start = scope['entry']
    if 'stage' in path:
        stage = path['stage']
        driver = TEST / 'cases' / stage['driver']
        if not driver.is_file() or entry_problem(stage['entry']):
            return False
        suite, _, case = variant['case'].partition('.')
        declaration = r'\bTEST(?:_F)?\(\s*' + re.escape(suite) + r'\s*,\s*' + re.escape(case) + r'\s*\)'
        if not re.search(declaration, cpp_code(source_text(driver))):
            return False
        operation = stage['entry'].split('::')[-1]
        if not any(re.search(r'\b' + re.escape(operation) + r'\s*\(', body)
                   for _, body in cpp_bodies(source_text(driver), stage['method'])):
            return False
        start = stage['entry']
    chain = [start, *path.get('via', [])]
    if 'event' in path:
        if entry_problem(chain[-1]):
            return False
        # Legacy registers handlers by message ID. Verify both emission and dispatch for that ID.
        event = path['event']
        sender, _, symbol = chain[-1].partition('#')
        token = re.escape(event['id'])
        if not any(re.search(r'\b' + token + r'\b', body)
                   for _, body in cpp_bodies(source_text(CORE / sender), symbol)):
            return False
        target, _, handler = event['handler'].partition('#')
        if entry_problem(event['handler']) or not re.search(
                r'(?:\[|\{)\s*' + token + r'\s*(?:\]|,)[^;]*?\b' + re.escape(handler.split('::')[-1]) +
                r'\s*\(', cpp_code(source_text(CORE / target))):
            return False
        if not all(production_calls(a, b) for a, b in zip(chain, chain[1:])):
            return False
        chain = [event['handler']]
    if chain[-1] != site:
        chain.append(site)
    return all(production_calls(a, b) for a, b in zip(chain, chain[1:]))


def in_mutation_scope(row, scenario, variant):
    """Bind a variant to its reviewed backend, entry and production function, including async handlers."""
    side = variant.get('backend')
    if side not in ('legacy', 'target') or variant['case'] != scenario.get(side, {}).get('test'):
        return False
    scope = scenario.get('mutation_scope', {}).get(side, {})
    if not scope.get('entry') or scope['entry'] != row.get(side + '_entry'):
        return False
    site = scope.get('sites', {}).get(variant['id'], '')
    file, _, symbol = site.partition('#')
    if file != variant['file'] or entry_problem(site):
        return False
    text = source_text(CORE / file)
    original = variant['original']
    if not original or text.count(original) != 1 or original == variant['variant']:
        return False
    offset = text.index(original)
    # Match the definition and its same-indent closing brace, never a call or a neighbouring function.
    name = symbol.rpartition('::')[2] if file.endswith('.h') else symbol
    return linked_site(scope, variant, site) and any(
        begin <= offset and offset + len(original.rstrip()) <= begin + len(body)
        for begin, body in cpp_bodies(text, name))


def proof_problems(row, record, scenarios):
    """Checks that each named variant or defect belongs to the scenario and was really detected."""
    found = []
    scenario = scenarios.get(row.get('scenario_id'), {})
    tests = {(scenario.get(side) or {}).get('test') for side in ('legacy', 'target')} - {None}
    for kind, known in proof_manifests().items():
        for name in row.get(kind) or []:
            entry = known.get(name)
            if not entry:
                found.append(f'{kind} names unknown {name}')
                continue
            case = entry['case'] if kind == 'mutations' else entry['legacy_case']
            if case not in tests:
                found.append(f'{name} runs {case}, which is not a case of {row.get("scenario_id")}')
            elif kind == 'mutations' and not in_mutation_scope(row, scenario, entry):
                found.append(f'{name} is outside the registered production path of {row.get("scenario_id")}')
            fact = record.get('proofs', {}).get(name)
            if row.get('evidence_status') == 'NOT_RUN':
                continue
            if not fact or not is_ancestor(fact['commit']):
                found.append(f'no execution of {name} is recorded in the current history')
            elif fact['status'] not in DETECTED or fact['proves'] != proof_content(kind, entry):
                found.append(f'the recorded execution of {name} does not prove its current definition')
    return found


def proof_content(kind, entry):
    """Returns the part of a manifest entry whose change invalidates an earlier proof."""
    keys = ('file', 'original', 'variant', 'case', 'expected_failure') if kind == 'mutations' else \
        ('commit', 'scenario', 'legacy_case', 'target_case', 'differing_rows', 'matching_rows')
    return hashlib.sha256(json.dumps([entry.get(key) for key in keys]).encode()).hexdigest()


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


def progress_problems(data, rows):
    """Rejects a task that reports an implementation or a review before its behaviors passed."""
    found = []
    for key in sorted({row.get('task_id') for row in rows} & set(data['tasks'])):
        task, stages = data['tasks'][key], data['tasks'][key].get('stage_status') or {}
        reviewed, finished = delivered(task)
        complete = task['status'] in COMPLETED or stages.get('T4', 'NOT_RUN') != 'NOT_RUN' or finished
        own = [row for row in rows if row.get('task_id') == key]
        stage = stages.get('T3', 'NOT_STARTED')
        if (stage.startswith('PARTIAL') or reviewed and stage.startswith(UNIMPLEMENTED)) and not complete:
            if not any(row.get('evidence_status') == 'BOTH_PASS' for row in own):
                found.append(f'{key}: T3 reports a partial implementation, but no registered behavior passed')
            continue
        implemented = complete or not stage.startswith(UNIMPLEMENTED)
        for row in own:
            if row.get('evidence_status') == 'BOTH_PASS':
                continue
            if complete or implemented and row.get('verification_mode') != 'DECISION_PENDING':
                found.append(f"{key}: the task reports progress, but {row.get('behavior_id')} is "
                             f"{row.get('evidence_status')}")
    return found


def reference_ledger():
    """
    Loads the ledger that the current one is compared with.

    This is the delivered branch, or the previous commit when HEAD itself is delivered or no remote branch exists.
    """
    head = git('rev-parse', 'HEAD').stdout.strip()
    base, _ = governance.trusted_base()
    content = git('show', (base if base and base != head else 'HEAD~1') + ':' + TASKS.relative_to(REPO).as_posix())
    return json.loads(content.stdout) if content.returncode == 0 else None


def removal_problems(data, rows, reference, approved):
    """Rejects registered claims that disappear or become weaker, and tasks that return to the exemption list."""
    if not reference:
        return []
    plan = data['legacy_evidence_review'].get('compatibility_evidence_migration') or {}
    # Pre-register branches still carry task and SIM associations that must be checked below.
    before = reference.get('legacy_evidence_review', {}).get('compatibility_evidence_migration')
    retired, current = plan.get('retired_behaviors', {}), {row.get('behavior_id'): row for row in rows}
    known, found = proof_manifests(), []
    for old in rows_of(reference):
        name = old['behavior_id']
        if any(re.search(r'\b' + re.escape(item) + r'\b', retired.get(name, '')) for item in approved):
            continue
        new = current.get(name)
        if not new:
            found.append(f'{name}: a registered behavior was removed; name the approved decision in retired_behaviors')
            continue
        # An undecided claim may become a settled one, but not the reverse.
        settled = old['verification_mode'] == 'DECISION_PENDING'
        found += [f'{name}: {key} changed from {old[key]} to {new.get(key)}' for key in CLAIM
                  if new.get(key) != old[key] and not (key == 'verification_mode' and settled)]
        removed = set(old.get('target_trigger') or []) - set(new.get('target_trigger') or [])
        explained = {item for item, reason in plan.get('trigger_changes', {}).get(name, {}).items()
                     if str(reason or '').strip()}
        if new.get('evidence_status') != 'BOTH_PASS' and removed - explained:
            found.append(f'{name}: target_trigger {sorted(removed - explained)} was removed before both backends '
                         'passed; explain it in trigger_changes')
        # A pattern that already finds a Target source ends the exemption; no explanation can take it away.
        for item in sorted(removed):
            hit = new.get('evidence_status') != 'BOTH_PASS' and triggered(dict(new, target_trigger=[item],
                                                                               task_id=new['task_id']), data)
            if hit and 'provides a Target implementation' in hit:
                found.append(f'{name}: the removed target_trigger {item} still finds a Target source ({hit})')
        # A variant that left its manifest is gone for a visible reason; a named one cannot be dropped silently.
        found += [f'{name}: the registered {item} was dropped' for kind in known for item in old.get(kind) or []
                  if item in known[kind] and item not in (new.get(kind) or [])]
    for key, task in reference['tasks'].items():
        lost = set(task.get('sim_ids') or []) - set(data['tasks'].get(key, {}).get('sim_ids') or [])
        found += [f'{key}: sim_ids lost {sorted(lost)}'] if lost else []
    returned = set(plan.get('pending_tasks', [])) - set(before['pending_tasks']) if before else set()
    return found + [f'{key}: a migrated task cannot return to pending_tasks' for key in sorted(returned)]


def migration_problems(data, rows):
    """Keeps the list of tasks without rows shrinking and bound to its baseline."""
    plan = data['legacy_evidence_review'].get('compatibility_evidence_migration')
    if not plan:
        return ['compatibility_evidence_migration is missing']
    if plan['baseline_commit'] != BASELINE:
        return [f'baseline_commit is fixed to {BASELINE}']
    content = git('show', BASELINE + ':' + TASKS.relative_to(REPO).as_posix())
    if content.returncode:
        return [f'baseline commit {BASELINE} is not available; fetch the full main history']
    before = json.loads(content.stdout)['tasks']
    pending, covered = plan['pending_tasks'], {row['task_id'] for row in rows}
    found = [f'{key}: task has evidence rows and must leave pending_tasks' for key in pending if key in covered]
    found += [f'{key}: new tasks cannot join pending_tasks' for key in pending if key not in before]
    for key, task in data['tasks'].items():
        if not task.get('sim_ids') or key in covered:
            continue
        if key not in pending:
            found.append(f'{key}: task has neither evidence rows nor a migration entry')
        elif key in before:
            stages = task.get('stage_status')
            # Compare like for like after separating component history from the unfinished whole card.
            # T1/T2, every original T3/T4 value and the overall status must still match the frozen ledger.
            if key == 'P2.1-T01' and governance.reviewed_card_slice(task):
                stages = {**stages, **task['admission']['component_review']}
            if (task.get('status') != before[key].get('status') or stages != before[key].get('stage_status')
                    or delivered(task)[0]):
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


def problems(data, scenarios=None, record=None, approved=None, reference=None):
    """Returns every claim that its evidence does not support."""
    scenarios = {row['id']: row for row in (capabilities() if scenarios is None else scenarios)}
    record = json.loads(RECORD.read_text()) if record is None else record
    approved = approved_decisions() if approved is None else approved
    rows, found = rows_of(data), []
    for row in rows:
        own = row_problems(row, data, scenarios, approved)
        own += [] if own else record_problems(row, record)
        own += proof_problems(row, record, scenarios)
        if row.get('verification_mode') != 'DECISION_PENDING' and not row.get('mutations'):
            own.append('no behavior variant proves that the scenario detects wrong code')
        found += [f"{row.get('behavior_id')}: {text}" for text in own]
    claimed = {row.get('scenario_id') for row in rows}
    found += [f'{key}: scenario records behavior rows but no task claims them' for key, row in scenarios.items()
              if row.get('observation') == 'behavior_trace' and key not in claimed]
    return found + requirement_problems(data, rows) + migration_problems(data, rows) + \
        progress_problems(data, rows) + removal_problems(data, rows, reference or reference_ledger(), approved)


def stale(rows):
    """Lists rows whose production entry or shared scenario changed after the recorded execution."""
    result = []
    for row in rows:
        files = [(CORE / row[key].partition('#')[0]).relative_to(REPO).as_posix()
                 for key in ('legacy_entry', 'target_entry') if row.get(key)]
        files += [path.relative_to(REPO).as_posix()
                  for path in (TEST / 'cases/shared').glob('*compatibility_scenario.h')]
        files.append((TEST / 'cases/shared/behavior_trace.h').relative_to(REPO).as_posix())
        if row.get('evidence_commit') and git('diff', '--quiet', row['evidence_commit'], '--', *files).returncode:
            result.append(row['behavior_id'])
    return result


def verdict(scenario, report):
    """Derives from one report what the execution of a scenario proves."""
    cases = {side: next((case for case in (report.get('backend_reports') or {}).get(side, {}).get('cases', [])
                         if scenario[side].get('test') and case['id'] == scenario[side]['test']), None)
             for side in ('legacy', 'target')}
    facts, traces = {}, {}
    for side, case in cases.items():
        if not case:
            continue
        trace = load_trace(case) if case['status'] in ('PASS', 'FAIL') else None
        facts[side] = {'case': case['id'], 'status': case['status']}
        traces[side] = trace
        if trace:
            outputs = json.dumps([[row['id'], row['input'], row['output']] for row in trace['rows']])
            facts[side].update(rows=len(trace['rows']), outputs_sha256=hashlib.sha256(outputs.encode()).hexdigest())
    passed = {side: bool(case) and case['status'] == 'PASS' for side, case in cases.items()}
    differential = report.get('differential') or {}
    touched = [key for key in ('differences', 'oracle_differences') for row in differential.get(key, [])
               if row.get('scenario') == scenario['id'] and not row.get('missing')]
    unresolved = any(row.get('scenario') == scenario['id'] for row in differential.get('open_differences', []))
    # A case without its rows, or with other inputs than the reviewed ones, proves nothing about the scenario.
    traced = all(trace and trace.get('reviewed_inputs') is True and
                 not row_source_errors(scenario, side, cases[side]['id'], trace)
                 for side, trace in traces.items())
    if not cases['legacy'] or (scenario['target'].get('test') and not cases['target']):
        facts['verdict'] = 'NOT_RUN'
    elif touched or not passed['legacy'] or (cases['target'] and not passed['target']):
        facts['verdict'] = 'FAIL'
    elif not traced:
        facts['verdict'] = 'NOT_RUN'
    elif scenario.get('implementation'):
        facts['verdict'] = scenario['implementation']
    elif unresolved:
        facts['verdict'] = 'DECISION_OPEN'
    elif scenario.get('differential') == 'SUPPORTED' and scenario['id'] in differential.get('scenarios', []) and \
            all(cases.values()) and not any(
            row.get('scenario') == scenario['id'] for row in differential.get('differences', [])):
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
    report['_runs'] = path.resolve().parent / 'runs'
    return report


def mutation_executed(root, row, entry):
    """Require the same case to pass, fail its named assertion, and pass after restoration."""
    if not root or row.get('recovered') is not True or row.get('status') != 'DETECTED':
        return False
    if any(row.get(key) != entry[key] for key in ('backend', 'case', 'file', 'expected_failure')):
        return False
    for key, label, status in (('baseline_report', 'before-' + entry['backend'], 'PASS'),
                               ('report', entry['id'], 'FAIL'),
                               ('recovery_report', 'recovery-' + entry['backend'], 'PASS')):
        # Use the packaged reports even when a run directory was moved to a different machine.
        session = Path(row.get(key) or '').parent.name
        path = root / label / session / 'result.json'
        if not session.startswith('sim-') or not path.resolve().is_relative_to(root) or not path.is_file():
            return False
        run = json.loads(path.read_text())
        cases = [case for case in run.get('cases', []) if case.get('id') == entry['case']]
        if len(cases) != 1 or not any(cmd.get('name') == 'host-build' and cmd.get('status') == 'PASS'
                                      for cmd in run.get('commands', [])):
            return False
        case = cases[0]
        if case.get('backend') != entry['backend'] or case.get('target') != entry['target'] or \
                case.get('status') != status or not case.get('valid_xml') or case.get('unsafe_runtime'):
            return False
        details = case.get('details', {})
        if status == 'FAIL' and (details.get('gtest') != 'FAIL' or not any(
                entry['expected_failure'] in text for text in details.get('failures', []))):
            return False
    return True


def proof_facts(report):
    """Extracts the detected variants and defects of one replay or mutation report."""
    kind = 'mutations' if report['action'] == 'mutate' else 'historical_defects'
    known = proof_manifests()[kind]
    facts = {}
    for row in report['results']:
        name = row['id']
        entry = known.get(name)
        if not entry:
            continue
        status = row['status']
        if status in DETECTED and (row.get('proves') != proof_content(kind, entry) or
                (kind == 'mutations' and not mutation_executed(report.get('_runs'), row, entry))):
            status = 'TEST_ENGINEERING_ERROR'
        facts[name] = {'commit': report['head'], 'status': status, 'proves': row.get('proves')}
    return facts


def record_reports(paths, data, previous=None):
    """Adds the executed facts of the claimed scenarios and keeps the older facts that a row still names."""
    scenarios = {row['id']: row for row in capabilities()}
    commits = {}
    named = {name for row in rows_of(data) for kind in proof_manifests() for name in row.get(kind) or []}
    proofs = {name: fact for name, fact in (previous or {}).get('proofs', {}).items() if name in named}
    for row in rows_of(data):
        kept = ((previous or {}).get('commits', {}).get(row.get('evidence_commit')) or {}).get(row['scenario_id'])
        if kept:
            commits.setdefault(row['evidence_commit'], {})[row['scenario_id']] = kept
    for path in paths:
        report = verified_report(path)
        if report.get('format') == PROOF_FORMAT:
            proofs.update({name: fact for name, fact in proof_facts(report).items() if name in named})
            continue
        for name in sorted({row['scenario_id'] for row in rows_of(data)} & set(scenarios)):
            facts = verdict(scenarios[name], report)
            if facts['verdict'] != 'NOT_RUN':
                commits.setdefault(report['head'], {})[name] = facts
    return {'format': FORMAT, 'command': 'behavior_evidence.py record',
            'purpose': 'Executed facts that support compatibility_evidence rows of SIM_Migration_Tasks.json.',
            'commits': commits, 'proofs': dict(sorted(proofs.items()))}


def admit(task_id, paths, data, base=None):
    """Returns the admission status of one task and every reason that blocks it."""
    failed, open_items = list(problems(data)), []
    task = data['tasks'][task_id]
    plan = task.get('compatibility_testing') or {}
    rows = [row for row in rows_of(data) if row['task_id'] == task_id]
    if not rows:
        open_items.append('the task has no compatibility evidence')
    if git('status', '--porcelain').stdout:
        open_items.append('the checkout has uncommitted changes')
    reports = [verified_report(path) for path in paths]
    failed += [f"{path}: source or tests changed after the tested commit {report['head']}"
               for path, report in zip(paths, reports) if not only_bookkeeping_since(report['head'])]
    scenarios = {row['id']: row for row in capabilities()}
    proofs = {}
    for report in reports:
        proofs.update(proof_facts(report) if report.get('format') == PROOF_FORMAT else {})
    for row in rows:
        states = {verdict(scenarios[row['scenario_id']], report)['verdict'] for report in reports
                  if report.get('format') != PROOF_FORMAT} - {'NOT_RUN'}
        if 'FAIL' in states:
            failed.append(f"{row['behavior_id']}: the comparison failed")
        elif states != {'BOTH_PASS'}:
            open_items.append(f"{row['behavior_id']}: {'/'.join(sorted(states)) or 'NOT_RUN'} in the given reports")
        if row['evidence_status'] != 'BOTH_PASS':
            open_items.append(f"{row['behavior_id']}: the ledger says {row['evidence_status']}")
        open_items += [f"{row['behavior_id']}: {name} was not detected in the given reports"
                       for name in row.get('mutations') or [] if proofs.get(name, {}).get('status') not in DETECTED]
    open_items += [f'missing evidence: {text}' for text in plan.get('missing_evidence', [])]
    facts = [(fact, entry) for fact in task.get('sim_ids', [])
             for entry in data['behavior_facts'][fact].get('open_items', [])
             if entry['blocks'] == 'T3' and task_id in entry['tasks']]
    open_items += [f"{fact}: {entry['item']}" for fact, entry in facts]
    # Undecided branches block delivery; approvals written by this change are not yet effective.
    commit, source = governance.trusted_base(base)
    trusted = governance.load_at(commit) if commit else None
    if trusted is None:
        open_items.append(f'no trusted base ({source}): approvals of this change cannot be verified')
    decided, waiting = governance.admission(task_id, data, trusted)
    failed += [f"{row['rule']} {row['message']}" for row in decided if row['task'] == task_id]
    global_violations = [f"{row['rule']} {row['message']}" for row in decided if row['task'] is None]
    open_items += waiting
    return {'format': 'behavior_admission/1', 'task': task_id, 'head': git('rev-parse', 'HEAD').stdout.strip(),
            'status': 'FAIL' if failed or global_violations else 'BLOCKED' if open_items else 'PASS',
            'violations': failed, 'global_violations': global_violations, 'open_items': open_items,
            'trusted_base': commit, 'waiting_for': waiting_for(open_items, facts, data, rows, trusted),
            'human_review': MANUAL_SCOPE}


def waiting_for(open_items, facts, data, rows, trusted=None):
    """Says who can close each open item: the AI with more evidence, a reserved decision that keeps the base, or a product device run."""
    external = {f"{fact}: {entry['item']}" for fact, entry in facts if entry.get('kind') == 'external'}
    roles = {key: row['decider_role'] for key, row in data['decision_register']['items'].items()}
    undecided = {row['behavior_id']: governance.normalize(row['open_decision']) for row in rows
                 if row.get('open_decision')}
    found = []
    for text in open_items:
        key = text.split(' ', 1)[0].rstrip(':')
        named = sorted(governance.cited(text) & set(roles))
        if key in roles:
            found.append({'item': text, 'category': 'HUMAN_DECISION', 'ai_may_fix': False, 'role': roles[key]})
        elif text == 'the checkout has uncommitted changes':
            found.append({'item': text, 'category': 'CLEAN_CHECKOUT', 'ai_may_fix': True, 'role': None})
        elif '批准记录不在可信基线中' in text:
            found.append({'item': text, 'category': 'HUMAN_DECISION', 'ai_may_fix': False,
                          'role': '架构负责人与业务负责人'})
        elif text.endswith('the ledger says DECISION_OPEN') or text.startswith('missing evidence: ') and named:
            # Old observations stay DECISION_OPEN until a new dual run. Never mistake missing
            # implementation evidence for a human decision, or a candidate grant for a trusted one.
            required = {undecided[key]} if key in undecided else set(named)
            unresolved = sorted(k for k in required if not (governance.delegated(data, k)
                                                            and governance.same_authority(data, trusted, k)))
            if required and not unresolved:
                found.append({'item': text, 'category': 'EVIDENCE_NEEDED', 'ai_may_fix': True, 'role': None})
                continue
            decision = unresolved[0] if unresolved else None
            found.append({'item': text, 'category': 'HUMAN_DECISION', 'ai_may_fix': False,
                          'role': roles.get(decision, '见该行为引用的 decision_register 条目')})
        elif text in external:
            found.append({'item': text, 'category': 'PRODUCT_DEVICE', 'ai_may_fix': False, 'role': '产品与真机验证'})
        elif text.startswith('no trusted base'):
            found.append({'item': text, 'category': 'MAINTAINER_REVIEW', 'ai_may_fix': False, 'role': '测试工程维护人'})
        else:
            found.append({'item': text, 'category': 'EVIDENCE_NEEDED', 'ai_may_fix': True, 'role': None})
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('action', choices=['check', 'record', 'admit'], nargs='?', default='check')
    parser.add_argument('--report', type=Path, action='append', default=[],
                        help='result.json of a dual-backend, replay or mutation run; repeat for several')
    parser.add_argument('--task', help='Task to admit')
    parser.add_argument('--base', help='with admit: trusted base commit (default: merge base with origin/main)')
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
            print(f'unknown task {args.task}', file=sys.stderr)
            return 1
        result = admit(args.task, args.report, data, args.base)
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
