#!/usr/bin/env python3
"""Compares ordered behavior rows recorded by two real production executions."""
import json
import re
from functools import lru_cache
from pathlib import Path

TEST = Path(__file__).resolve().parents[1]
PROPERTY = 'behavior_trace'
FORMAT = 'behavior_trace/1'
APPROVED = TEST / 'config/approved_compatibility_contracts.json'
OPEN_STATES = ('REACHABILITY_UNPROVEN', 'DECISION_OPEN')
STATES = ('DEFINED', *OPEN_STATES)


def load_trace(case):
    """Returns the trace of one executed case, or None when the case recorded no trace."""
    payload = (case or {}).get('details', {}).get('properties', {}).get(PROPERTY)
    if not payload:
        return None
    trace = json.loads(payload)
    if trace.get('format') != FORMAT or not trace.get('rows'):
        raise ValueError(f"{case.get('id')}: unsupported or empty behavior trace")
    names = [row['id'] for row in trace['rows']]
    if len(names) != len(set(names)) or any(row['status'] not in STATES for row in trace['rows']):
        raise ValueError(f"{case.get('id')}: repeated row or undefined row state")
    return trace


@lru_cache(maxsize=64)
def cpp_code(text):
    """Keep byte positions stable while removing non-code tokens from the reviewed C++ snippets."""
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
                    lambda m: re.sub(r'[^\n]', ' ', m[0]), text, flags=re.S)


@lru_cache(maxsize=512)
def cpp_bodies(text, symbol):
    """Lists offsets and code of standalone C++ definitions, ignoring calls, comments and strings."""
    masked = cpp_code(text)
    signature = r'^( *)[\w:<>,*& ]*\b' + re.escape(symbol) + r'\s*\([^;{}]*\)[^;{}]*\{'
    found = []
    for match in re.finditer(signature, masked, re.M):
        end = masked.find('\n' + match[1] + '}', match.end())
        if end > match.end():
            found.append((match.end(), masked[match.end():end]))
    return tuple(found)


def returned_observation(body, field, required):
    """Follow a returned field through local initializers. An unused read or an assertion proves no output."""
    returns = re.findall(r'\breturn\s+([^;]+);', body)
    if not returns:
        return False
    expr = returns[-1].strip()
    if field is not None:
        if not expr.startswith('{'):
            return False
        fields = expr[1:-1].split(',')
        if field >= len(fields):
            return False
        expr = fields[field]
    return depends_on(body, expr, required)


def depends_on(body, expr, required):
    """Check references reachable from the observed expression through simple local assignments."""
    values = dict(re.findall(r'\b(\w+)\s*=(?!=)\s*([^;]+);', body))
    pending = set(re.findall(r'\b\w+\b', expr))
    seen = set()
    while pending:
        name = pending.pop()
        seen.add(name)
        pending.update(set(re.findall(r'\b\w+\b', values.get(name, ''))) - seen)
    return bool(required) and set(required) <= seen


def checked_output(text, row, required):
    """Check the actual argument of trace.Check, excluding labels, input and expected values."""
    code = cpp_code(text)
    for call in re.finditer(r'\btrace\.Check\(([^;]*)\)\s*;', code):
        args = call[1].split(',', 4)
        if len(args) != 5:
            continue
        name_end = call.start(1) + len(args[0]) + len(args[1]) + 1
        if row + '"' in text[call.start(1):name_end]:
            return depends_on(code[:call.start()], args[4], required)
    return False


def collection_errors(contract, backend):
    """Check sensitive driver outputs even if both traces were labelled with the expected operation."""
    checks = contract.get('collection_checks', {}).get(backend, {})
    if not checks:
        return []
    path = TEST / 'cases' / checks['driver']
    text = path.read_text() if path.is_file() else ''
    errors = []
    shared = contract.get('checked_outputs', {})
    if shared:
        scenario = TEST / 'cases/shared' / shared['file']
        calls = scenario.read_text() if scenario.is_file() else ''
        for row, required in shared['rows'].items():
            if not checked_output(calls, row, required):
                errors.append({'scenario': contract['id'], 'backend': backend, 'row': row,
                               'reason': 'OBSERVATION_VALUE_DISCONNECTED', 'driver': shared['file']})
    for method, check in checks['methods'].items():
        bodies = list(cpp_bodies(text, method))
        if len(bodies) != 1 or not returned_observation(bodies[0][1], check.get('field'), check['requires']):
            errors.append({'scenario': contract['id'], 'backend': backend, 'row': check['row'],
                           'reason': 'OBSERVATION_VALUE_DISCONNECTED', 'driver': checks['driver'], 'method': method})
    return errors


def row_source_errors(contract, backend, case_id, trace):
    """Match the executing driver and each observed field to its reviewed collection operation."""
    rules = contract.get('row_sources') or {}
    expected_case = contract.get(backend, {}).get('test')
    errors = collection_errors(contract, backend)
    for row in trace['rows']:
        name = row['id']
        source = rules.get(name) or rules.get(name.rsplit('/', 1)[-1])
        if not source:
            source = rules.get('input:' + row['input'].partition(' ')[0]) or rules.get('*')
        if not expected_case or case_id != expected_case or not source or row.get('source') != source:
            errors.append({'scenario': contract.get('id'), 'backend': backend, 'row': name,
                           'reason': 'OBSERVATION_SOURCE_MISMATCH', 'expected': source,
                           'actual': row.get('source'), 'case': case_id, 'expected_case': expected_case})
    return errors


def approved_decisions(path=APPROVED):
    """Lists decisions that a person has approved as a Target difference."""
    contracts = json.loads(Path(path).read_text())['contracts']
    return {key for key, row in contracts.items() if row['status'] == 'APPROVED_TARGET_BEHAVIOR'}


def first_divergence(left, right):
    """Returns the first differing character position of two outputs."""
    return next((index for index, pair in enumerate(zip(left, right)) if pair[0] != pair[1]),
                min(len(left), len(right)))


def compare_traces(scenario, legacy, target, approvals=None, approved=None):
    """
    Sorts row differences by what they mean for a compatibility claim.

    differences: defined behavior differs, or an exemption has no approved decision.
    open: the row has no reachability proof or no ruling, so neither side is accepted.
    approved: the difference is covered by an approved decision.
    engineering: the two processes did not execute the same inputs.
    """
    result = {'differences': [], 'open': [], 'approved': [], 'engineering': []}
    approvals = approvals or {}
    approved = approved_decisions() if approved is None else approved
    pairs = [[(row['id'], row['input'], row['status']) for row in side['rows']] for side in (legacy, target)]
    if pairs[0] != pairs[1] or legacy.get('seed') != target.get('seed'):
        index = next((i for i, pair in enumerate(zip(*pairs)) if pair[0] != pair[1]), min(map(len, pairs)))
        result['engineering'].append({
            'scenario': scenario, 'reason': 'INPUT_MISMATCH', 'row_index': index,
            'legacy_rows': len(pairs[0]), 'target_rows': len(pairs[1]),
            'legacy': pairs[0][index] if index < len(pairs[0]) else None,
            'target': pairs[1][index] if index < len(pairs[1]) else None})
        return result
    for index, (left, right) in enumerate(zip(legacy['rows'], target['rows'])):
        if left['output'] == right['output']:
            continue
        row = {'scenario': scenario, 'row': left['id'], 'row_index': index, 'input': left['input'],
               'row_status': left['status'], 'legacy': left['output'], 'target': right['output'],
               'first_divergence': first_divergence(left['output'], right['output'])}
        decision = approvals.get(left['id'])
        if decision in approved:
            result['approved'].append({**row, 'decision': decision})
        elif decision:
            result['differences'].append({**row, 'reason': 'UNAPPROVED_DECISION', 'decision': decision})
        elif left['status'] in OPEN_STATES:
            result['open'].append(row)
        else:
            result['differences'].append(row)
    return result


def oracle_mismatches(scenario, backend, trace):
    """Lists rows that left the value recorded from Legacy; open rows bind only Legacy."""
    return [{'backend': backend, 'scenario': scenario, 'row': row['id'], 'input': row['input'],
             'expected': row['expected'], 'actual': row['output']}
            for row in trace['rows'] if 'expected' in row and row['output'] != row['expected'] and
            (backend == 'legacy' or row['status'] == 'DEFINED')]
