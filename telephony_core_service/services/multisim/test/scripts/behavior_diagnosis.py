#!/usr/bin/env python3
"""
Turns a dual-backend report into findings that a developer or an AI assistant can act on.

Every finding is copied from executed results and from the registered ledger. Nothing is
guessed: an unknown field stays null, and the advice follows from the failure type only.
"""
import argparse
import json
from pathlib import Path

from backend_selector import selected_scenarios
from behavior_evidence import entry_problem, load_tasks, registered_tests, rows_of
from behavior_trace import load_trace, oracle_mismatches

FORMAT = 'behavior_diagnosis/1'
SAMPLES = 5
NEXT_STEPS = {
    'BEHAVIOR_MISMATCH': 'Follow the input through both entries and correct the Target. Do not change the expected '
                         'value, the Legacy code or the comparison.',
    'LEGACY_BASELINE_CHANGED': 'Legacy no longer returns its recorded value. Find the Legacy or test-input change '
                               'before judging the Target.',
    'DECISION_OPEN': 'Check the trusted task rule. Gather missing evidence or escalate uncovered scope. Do not claim '
                     'compatibility and do not add an exemption.',
    'TARGET_NOT_IMPLEMENTED': 'Implement the Target, connect it to the existing scenario and register the Target '
                              'case. The Legacy rows are the required behavior.',
    'EVIDENCE_MISSING': 'Run the scenario on both backends and record the report of that commit.',
    'ENTRY_INVALID': 'Correct the registered entry so that it names a definition in the current source.',
    'ENVIRONMENT_MISSING': 'Prepare the missing dependency named in the reason, then run the same command again.',
    'TEST_ENGINEERING_ERROR': 'Repair the build, the test driver or the test input first. This result says nothing '
                              'about the business behavior.',
}


def describe(scenario, ledger):
    """Collects the registered context of one scenario."""
    entry = next((row for row in ledger if row['scenario_id'] == scenario['id']), {})
    tests = {side: scenario[side].get('test') for side in ('legacy', 'target')}
    return {
        'task': entry.get('task_id'), 'behavior': entry.get('behavior_id'), 'scenario': scenario['id'],
        'legacy_entry': entry.get('legacy_entry'), 'target_entry': entry.get('target_entry'),
        'legacy_case': tests['legacy'], 'target_case': tests['target'],
        'contract': {'approved_decision': entry.get('approved_decision'),
                     'open_decision': entry.get('open_decision') or scenario.get('open_decision'),
                     'observable_effects': entry.get('observable_effects', [])}}


def commands(scenario):
    """Returns commands that repeat exactly this scenario."""
    entry = 'python3 -B telephony_core_service/services/multisim/test/scripts/test.py run'
    rows = {'both': f'{entry} --backend both --filter {scenario["id"]}'}
    for side in ('legacy', 'target'):
        if scenario[side].get('test'):
            rows[side] = f'{entry} --backend {side} --filter {scenario[side]["test"]}'
    return rows


def finding(kind, scenario, ledger, report, **details):
    return {'type': kind, **describe(scenario, ledger), 'head': report.get('head'),
            'uncommitted_files': len(report.get('uncommitted_files', [])), **details,
            'reproduce': commands(scenario), 'next_step': NEXT_STEPS[kind]}


def summarize(rows):
    """Names the first difference and the observations that changed."""
    first = min(rows, key=lambda row: row['row_index'])
    effects = list(dict.fromkeys(row['row'].rsplit('/', 1)[-1] for row in rows if '/' in row['row']))
    return {'first_difference': {key: first.get(key) for key in
                                 ('row', 'row_index', 'input', 'legacy', 'target', 'first_divergence')},
            'difference_count': len(rows), 'changed_observations': effects,
            'samples': [{key: row.get(key) for key in ('row', 'input', 'legacy', 'target')} for row in rows[:SAMPLES]]}


def irregular_end(report, scenario):
    """Returns why a registered case did not reach a business verdict."""
    for command in report.get('commands', []):
        if command['name'] == 'host-build' and command['status'] != 'PASS':
            kind = 'ENVIRONMENT_MISSING' if command['status'] == 'BLOCKED' else 'TEST_ENGINEERING_ERROR'
            reason = report.get('build', {}).get('error') or 'Host build failed; see host-build.log'
            return kind, reason
    for side in ('legacy', 'target'):
        name = scenario[side].get('test')
        case = next((row for row in report.get('cases', []) if row['id'] == name), None)
        if name and case and (case['status'] not in ('PASS', 'FAIL') or case.get('unsafe_runtime') or
                              not case.get('valid_xml', True)):
            return 'TEST_ENGINEERING_ERROR', f"{name} ended with {case['status']} before its verdict"
        if name and case and case['status'] == 'FAIL':
            try:
                traced = load_trace(case)
            except ValueError as error:
                return 'TEST_ENGINEERING_ERROR', str(error)
            if scenario.get('observation') == 'behavior_trace' and not traced:
                return 'TEST_ENGINEERING_ERROR', f'{name} failed before it recorded its rows'
    return None, None


def legacy_drift(report, scenario):
    """Lists Legacy rows that left their recorded value, also when no Target exists to compare with."""
    case = next((row for row in report.get('cases', []) if row['id'] == scenario['legacy'].get('test')), None)
    trace = load_trace(case)
    return oracle_mismatches(scenario['id'], 'legacy', trace) if trace else []


def failed_cases(report, scenario):
    """Lists the failed assertions of the registered cases."""
    names = {scenario[side].get('test') for side in ('legacy', 'target')}
    return [{'case': case['id'], 'failures': case['details'].get('failures', [])[:SAMPLES]}
            for case in report.get('cases', []) if case['id'] in names and case['status'] == 'FAIL']


def invalid_entry(scenario, ledger):
    """Returns which registered entry or case no longer exists in the source."""
    entry = describe(scenario, ledger)
    for key in ('legacy_entry', 'target_entry'):
        problem = entry_problem(entry[key]) if entry[key] else None
        if problem:
            return f'{key}: {problem}'
    return next((f'{entry[key]} is not a case of the current source' for key in ('legacy_case', 'target_case')
                 if entry[key] and entry[key] not in registered_tests()), None)


def diagnose(report, test_filter='*', tasks=None, scenarios=None):
    """Returns the findings of every selected scenario that did not pass."""
    ledger = rows_of(tasks or load_tasks())
    scenarios = selected_scenarios(test_filter) if scenarios is None else scenarios
    differential = report.get('differential') or {}
    found = []
    for scenario in scenarios:
        def add(kind, scenario=scenario, **details):
            found.append(finding(kind, scenario, ledger, report, **details))

        kind, reason = irregular_end(report, scenario)
        if not kind:
            reason = invalid_entry(scenario, ledger)
            kind = reason and 'ENTRY_INVALID'
        if kind:
            add(kind, reason=reason)
            continue
        before = len(found)
        drift = legacy_drift(report, scenario)
        if drift:
            add('LEGACY_BASELINE_CHANGED', samples=drift[:SAMPLES], difference_count=len(drift))
        failures = failed_cases(report, scenario)
        legacy_run = next((row for row in report.get('cases', []) if row['id'] == scenario['legacy'].get('test')), None)
        if scenario.get('implementation') and not load_trace(legacy_run):
            add('EVIDENCE_MISSING', reason='No legacy result was recorded')
        if scenario.get('implementation') == 'TARGET_NOT_IMPLEMENTED':
            if failures and not drift:
                add('TEST_ENGINEERING_ERROR', reason='An assertion outside the compared rows failed', detail=failures)
            add('TARGET_NOT_IMPLEMENTED', reason=scenario['target'].get('reason'))
            continue
        own = {key: [row for row in differential.get(key, []) if row.get('scenario') == scenario['id']]
               for key in ('differences', 'open_differences', 'oracle_differences')}
        engineering = {'INPUT_MISMATCH': 'The two backends executed different inputs',
                       'OBSERVATION_SOURCE_MISMATCH': 'A reviewed row has no matching observation source'}
        for row in own['differences']:
            if row.get('missing'):
                if scenario.get('implementation') == 'DECISION_OPEN':
                    add('DECISION_OPEN', reason=scenario['target'].get('reason'))
                else:
                    add('EVIDENCE_MISSING', reason=f"No {row['missing']} result was recorded")
            elif row.get('reason') in engineering:
                add('TEST_ENGINEERING_ERROR', reason=engineering[row['reason']], detail=row)
        business = [row for row in own['differences'] if 'missing' not in row and row.get('reason') not in engineering]
        rows = [row for row in business if 'row' in row]
        if rows:
            add('BEHAVIOR_MISMATCH', **summarize(rows))
        elif business:
            add('BEHAVIOR_MISMATCH', detail=business)
        if own['open_differences']:
            add('DECISION_OPEN', **summarize(own['open_differences']))
        legacy = [row for row in own['oracle_differences'] if row.get('backend') == 'legacy']
        if legacy and not drift:
            add('LEGACY_BASELINE_CHANGED', samples=legacy[:SAMPLES], difference_count=len(legacy))
        elif own['oracle_differences'] and not rows and not legacy:
            add('BEHAVIOR_MISMATCH', detail=own['oracle_differences'][:SAMPLES])
        if not any(own.values()) and scenario.get('implementation') == 'DECISION_OPEN':
            add('DECISION_OPEN', reason=scenario['target'].get('reason'))
        if failures and all(item['type'] in ('DECISION_OPEN', 'EVIDENCE_MISSING') for item in found[before:]):
            add('TEST_ENGINEERING_ERROR', reason='An assertion outside the compared rows failed', detail=failures)
    return {'format': FORMAT, 'head': report.get('head'), 'status': report.get('status'), 'findings': found}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('report', type=Path, help='result.json of a dual-backend run')
    parser.add_argument('--filter', default='*')
    args = parser.parse_args()
    print(json.dumps(diagnose(json.loads(args.report.read_text()), args.filter), ensure_ascii=False, indent=2))


if __name__ == '__main__':
    main()
