#!/usr/bin/env python3
"""Compares ordered behavior rows recorded by two real production executions."""
import json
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
