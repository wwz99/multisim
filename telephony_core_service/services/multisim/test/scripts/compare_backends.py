#!/usr/bin/env python3
"""Normalize and compare independently executed Legacy/Target reports."""
import argparse
import json
from pathlib import Path

DEFAULT_FIELDS = ('status', 'scenario', 'api_result', 'primary_role', 'default_data_role',
                  'parameters', 'notifications', 'device_switch_commands', 'retry_count')
C0 = 'SIM028-LEGACY-C0-DUAL-PRIMARY0'
TEST = Path(__file__).resolve().parents[1]
import sys
sys.path.insert(0, str(TEST / 'cases/internal'))
from primary_expectations import differential_oracle
from backend_selector import capabilities
from behavior_trace import compare_traces, load_trace, oracle_mismatches, row_source_errors

C0_ORACLE = differential_oracle(C0)
DATA_CONTRACT = json.loads((TEST / 'cases/data/default_data_contract.json').read_text())
SHOW_NUMBER_CONTRACT = json.loads((TEST / 'cases/data/show_number_contract.json').read_text())
IMS_PREFERENCE_CONTRACT = json.loads((TEST / 'cases/data/ims_preference_contract.json').read_text())
IMS_REPLACEMENT_CONTRACT = json.loads((TEST / 'cases/data/ims_replacement_contract.json').read_text())
ROLE_REPLACEMENT_CONTRACT = json.loads((TEST / 'cases/data/default_role_replacement_contract.json').read_text())
ROLE_COMPATIBILITY = ROLE_REPLACEMENT_CONTRACT.get('compatibility', {})
PRIMARY_REPLACEMENT_CONTRACTS = json.loads((TEST / 'cases/data/primary_replacement_contract.json').read_text())
REAL_SIM_COUNT_CONTRACT = json.loads((TEST / 'cases/data/real_sim_count_contract.json').read_text())
PHYSICAL_CARD_STATE_CONTRACT = json.loads((TEST / 'cases/data/physical_card_state_contract.json').read_text())
METADATA_CONTRACT = json.loads((TEST / 'cases/data/account_metadata_contract.json').read_text())
CALL_MESSAGE_CONTRACTS = json.loads((TEST / 'cases/data/default_voice_sms_contract.json').read_text())['scenarios']
OBSERVATION_SOURCES = 'behavior_observation_sources'


def trace_scenarios(rows=None):
    """Lists scenarios that publish behavior rows, with the decision approved for each exempt row."""
    return {row['id']: row.get('approved_rows', {}) for row in (capabilities() if rows is None else rows)
            if row.get('observation') == 'behavior_trace'}


def load_oracle(scenario, backend=None):
    if scenario == PHYSICAL_CARD_STATE_CONTRACT['id']:
        return PHYSICAL_CARD_STATE_CONTRACT['expect']
    if scenario == REAL_SIM_COUNT_CONTRACT['id']:
        return REAL_SIM_COUNT_CONTRACT['expect']
    if scenario == SHOW_NUMBER_CONTRACT['id']:
        return SHOW_NUMBER_CONTRACT['expect']
    if scenario == IMS_PREFERENCE_CONTRACT['id']:
        return IMS_PREFERENCE_CONTRACT['expect']
    if scenario == IMS_REPLACEMENT_CONTRACT['id']:
        return IMS_REPLACEMENT_CONTRACT['expect']
    if scenario == ROLE_REPLACEMENT_CONTRACT['id']:
        return ROLE_REPLACEMENT_CONTRACT['expect']
    if scenario in PRIMARY_REPLACEMENT_CONTRACTS:
        return PRIMARY_REPLACEMENT_CONTRACTS[scenario]['expect']
    if scenario in ROLE_COMPATIBILITY:
        policy = ROLE_COMPATIBILITY[scenario]
        trace = list(policy['trace'])
        if backend == 'legacy':
            for event in policy.get('CD-ROLE-02', []):
                trace.insert(event['legacy_index'], event['envelope'])
        return {'trace': trace}
    if scenario == METADATA_CONTRACT['id']:
        return METADATA_CONTRACT['expect']
    if scenario in CALL_MESSAGE_CONTRACTS:
        return CALL_MESSAGE_CONTRACTS[scenario]
    if scenario == DATA_CONTRACT['id']:
        return DATA_CONTRACT['expect']
    return differential_oracle(scenario)


def _legacy_observation(case):
    value = case.get('details', {}).get('properties', {}).get('primary_observation')
    return json.loads(value) if value else None


def _target_observation(case):
    value = case.get('details', {}).get('properties', {}).get('primary_observation')
    return json.loads(value) if value else None


def normalized_data(case):
    result = {'status': case.get('status'), 'scenario': case.get('scenario')}
    payload = case.get('details', {}).get('properties', {}).get('default_data_observation')
    if not payload:
        return {}
    source = json.loads(payload)
    public, parameters = source['public'], source['parameters']
    trace = []
    announced = []
    api_result = None
    for event in source['events']:
        kind, fields = event['kind'], event['fields']
        if kind == 'parameter_write':
            trace.append([kind, fields['key'], fields['value']])
        elif kind == 'publication':
            trace.append([kind, fields['action']])
            announced.append(int(fields['sim']))
        elif kind == 'diagnostic':
            trace.append([kind, fields['name']])
        elif kind == 'api_return':
            api_result = int(fields['result'])
            trace.append([kind, api_result])
        else:
            trace.append([kind])
    subscription = int(public.get('subscription', -1))
    # Legacy and Target allocate different IDs. Validate the relation on each backend.
    return {**result, 'api_result': api_result, 'primary_role': int(public.get('primary', -1)),
            'default_data_role': int(public.get('data', -1)), 'data_identity_matches': subscription > 0 and
            announced == [subscription],
            'primary_parameter': int(parameters.get('persist.telephony.MainSlotId', public.get('primary', -1))),
            'data_parameter': int(parameters.get('persist.telephony.MainCellularDataSlotId',
                                              public.get('data', -1))),
            'trace': trace}


def normalized(case):
    if not case:
        return {}
    scenario = case.get('scenario')
    trace = load_trace(case)
    if trace:
        return {'scenario': scenario, 'status': case.get('status'), 'case': case.get('id'), 'behavior_trace': trace,
                OBSERVATION_SOURCES: case.get('details', {}).get('properties', {}).get(OBSERVATION_SOURCES)}
    if scenario in trace_scenarios():
        return {}
    observation = None
    if scenario == PHYSICAL_CARD_STATE_CONTRACT['id']:
        observation = 'physical_card_state_observation'
    elif scenario == REAL_SIM_COUNT_CONTRACT['id']:
        observation = 'real_sim_count_observation'
    elif scenario == SHOW_NUMBER_CONTRACT['id']:
        observation = 'show_number_observation'
    elif scenario == IMS_PREFERENCE_CONTRACT['id']:
        observation = 'ims_preference_observation'
    elif scenario == IMS_REPLACEMENT_CONTRACT['id']:
        observation = 'ims_replacement_observation'
    elif scenario == ROLE_REPLACEMENT_CONTRACT['id']:
        observation = 'default_role_replacement_observation'
    elif scenario in PRIMARY_REPLACEMENT_CONTRACTS:
        observation = 'primary_replacement_observation'
    elif scenario in ROLE_COMPATIBILITY:
        observation = ROLE_COMPATIBILITY[scenario]['observation']
    elif scenario == METADATA_CONTRACT['id']:
        observation = 'account_metadata_observation'
    elif scenario in CALL_MESSAGE_CONTRACTS:
        observation = 'default_call_message_observation'
    if observation:
        payload = case.get('details', {}).get('properties', {}).get(observation)
        if not payload:
            return {}
        return {'scenario': case['scenario'], 'status': case['status'], **json.loads(payload)}
    if case.get('scenario') == DATA_CONTRACT['id']:
        return normalized_data(case)
    observation = _legacy_observation(case) or _target_observation(case)
    if case.get('scenario') == C0 and observation is None:
        return {'status': case.get('status'), 'scenario': C0, 'measurement': 'MISSING'}
    if observation and 'public' in observation:
        public = observation['public']
        parameters = observation.get('parameters', {})
        events = observation.get('events', [])
        notifications = []
        device_calls = 0
        retries = 0
        for event in events:
            if event.get('kind') == 'publication':
                action = event.get('fields', {}).get('action', '')
                if 'DEFAULT_MAIN_SUBSCRIPTION_CHANGED' in action:
                    notifications.append('primary')
                elif 'DEFAULT_DATA_SUBSCRIPTION_CHANGED' in action:
                    notifications.append('data')
            if event.get('kind') in ('ril_primary', 'ril_protocol'):
                device_calls += 1
            if event.get('kind') == 'retry':
                retries += 1
        return {
            'status': case.get('status'), 'scenario': case.get('scenario'),
            'api_result': int(next((event.get('fields', {}).get('result')
                for event in events if event.get('kind') == 'api_return'),
                public.get('primary_result', -1))),
            'primary_role': int(public.get('primary', -1)),
            'default_data_role': int(public.get('data', -1)),
            'parameters': {
                **({'primary_iccid': parameters.get('persist.telephony.MainCard.Iccid')}
                   if int(public.get('primary', -1)) != 0 and
                      parameters.get('persist.telephony.MainCard.Iccid') is not None else {}),
                'user_preference': parameters.get('persist.telephony.userPreferPrimarySlot') == 'true',
                'primary_slot': int(parameters.get('persist.telephony.MainSlotId') or public.get('primary', -1)),
                'default_data_slot': int(parameters.get('persist.telephony.MainCellularDataSlotId') or public.get('data', -1)),
            },
            'notifications': notifications, 'device_switch_commands': device_calls,
            'retry_count': max(0, len({event.get('fields', {}).get('session')
                                       for event in events if event.get('kind') == 'ril_protocol' and
                                       event.get('fields', {}).get('session') is not None}) - 1),
        }
    if observation:
        result = dict(observation)
        result['status'] = case.get('status')
        result['scenario'] = case.get('scenario')
        if result.get('primary_role') == 0 and isinstance(result.get('parameters'), dict):
            result['parameters'] = dict(result['parameters'])
            result['parameters'].pop('primary_iccid', None)
        return {key: result[key] for key in DEFAULT_FIELDS if key in result}
    return {key: case[key] for key in DEFAULT_FIELDS if key in case}


def observation_differences(scenario, backend, observation, required):
    """Rejects a reviewed row when the execution lacks its declared observation source."""
    if not required:
        return []
    payload = observation.get(OBSERVATION_SOURCES)
    try:
        actual = json.loads(payload) if isinstance(payload, str) else None
    except ValueError:
        actual = None
    actual = actual if isinstance(actual, dict) else {}
    rows = {row['id'] for row in observation['behavior_trace']['rows']}
    return [{'scenario': scenario, 'backend': backend, 'reason': 'OBSERVATION_SOURCE_MISMATCH',
             'row': row, 'expected': source, 'actual': actual.get(row)}
            for row, source in required.items() if row not in rows or actual.get(row) != source]


def compare(left, right, required_scenarios=None, approved_differences=None, open_differences=None):
    def index(cases):
        rows = {}
        duplicates = set()
        for case in cases:
            scenario = case.get('scenario')
            if not scenario:
                continue
            if scenario in rows:
                duplicates.add(scenario)
            else:
                rows[scenario] = normalized(case)
        return rows, duplicates
    left_index, left_duplicates = index(left)
    right_index, right_duplicates = index(right)
    if required_scenarios is None:
        required_scenarios = sorted(set(left_index) & set(right_index))
    scenarios = sorted(set(required_scenarios))
    registered = {entry['id']: entry for entry in capabilities()}
    differences = []
    for scenario in scenarios:
        if scenario in left_duplicates or scenario in right_duplicates:
            differences.append({'scenario': scenario, 'duplicate': 'legacy' if scenario in left_duplicates else 'target'})
            continue
        a, b = left_index.get(scenario), right_index.get(scenario)
        if not a or not b:
            differences.append({'scenario': scenario, 'missing': 'legacy' if not a else 'target'})
            continue
        if 'behavior_trace' in a and 'behavior_trace' in b:
            contract = registered.get(scenario, {})
            if contract.get('differential') != 'SUPPORTED':
                differences.append({'scenario': scenario, 'reason': 'UNSUPPORTED_COMPARISON'})
                continue
            for side, observed in (('legacy', a), ('target', b)):
                differences += row_source_errors(contract, side, observed['case'], observed['behavior_trace'])
            sources = contract.get('observation_sources', {})
            differences += observation_differences(scenario, 'legacy', a, sources.get('legacy'))
            differences += observation_differences(scenario, 'target', b, sources.get('target'))
            rows = compare_traces(scenario, a['behavior_trace'], b['behavior_trace'], contract.get('approved_rows'))
            differences += rows['engineering'] + rows['differences']
            if approved_differences is not None:
                approved_differences += rows['approved']
            if open_differences is not None:
                open_differences += rows['open']
            elif rows['open']:
                differences += rows['open']
            continue
        if scenario == IMS_REPLACEMENT_CONTRACT['id']:
            approved = IMS_REPLACEMENT_CONTRACT['CD-02']
            actual = {'legacy': a.get('unbound'), 'target': b.get('unbound')}
            if actual != approved:
                differences.append({'scenario': scenario, 'contract': 'CD-02',
                                    'expected': approved, 'actual': actual})
            else:
                a = {key: value for key, value in a.items() if key != 'unbound'}
                b = {key: value for key, value in b.items() if key != 'unbound'}
        role_events = ROLE_COMPATIBILITY.get(scenario, {}).get('CD-ROLE-02', [])
        if role_events and a.get('trace') == load_oracle(scenario, 'legacy')['trace'] and \
                b.get('trace') == load_oracle(scenario, 'target')['trace']:
            if approved_differences is not None:
                approved_differences.append({'scenario': scenario, 'decision': 'CD-ROLE-02',
                                             'legacy_only': role_events})
            a = {**a, 'trace': b['trace']}
        if a != b:
            fields = sorted(set(a) | set(b))
            differences.append({'scenario': scenario, 'fields': [
                {'field': field, 'legacy': a.get(field), 'target': b.get(field)}
                for field in fields if a.get(field) != b.get(field)]})
    return scenarios, differences


def compare_reports(left, right, required_scenarios, compare_oracle=True):
    approved_differences = []
    open_differences = []
    scenarios, differences = compare(left.get('cases', []), right.get('cases', []), required_scenarios,
                                     approved_differences, open_differences)
    statuses = (left.get('status'), right.get('status'))
    missing = any(item.get('missing') for item in differences)
    executed = bool(scenarios) and not missing
    oracle_differences = []
    if compare_oracle and executed:
        for scenario in scenarios:
            indexes = []
            for report in (left, right):
                by_scenario = {case.get('scenario'): normalized(case) for case in report.get('cases', [])}
                indexes.append(by_scenario.get(scenario, {}))
            for backend, value in zip(('legacy', 'target'), indexes):
                if 'behavior_trace' in value:
                    oracle_differences += oracle_mismatches(scenario, backend, value['behavior_trace'])
                    continue
                oracle = load_oracle(scenario, backend)
                mismatches = {key: {'expected': expected, 'actual': value.get(key)}
                              for key, expected in oracle.items() if value.get(key) != expected}
                if mismatches:
                    oracle_differences.append({'backend': backend, 'scenario': scenario, 'fields': mismatches})
    if missing or not executed or any(status in ('BLOCKED', 'NOT_RUN', 'UNSUPPORTED') for status in statuses):
        overall = 'BLOCKED'
    elif 'FAIL' in statuses or differences or oracle_differences:
        overall = 'FAIL'
    elif open_differences:
        # Both sides ran, but no contract says which result is right. This is not a pass.
        overall = 'BLOCKED'
    else:
        overall = 'PASS'
    return {
        'legacy': statuses[0], 'target': statuses[1],
        'oracle': 'NOT_RUN' if not compare_oracle else ('BLOCKED' if not executed else
                  ('FAIL' if oracle_differences else 'PASS')),
        'oracle_differences': oracle_differences,
        'legacy_target': 'BLOCKED' if not executed else ('FAIL' if differences else 'BLOCKED' if open_differences else
                                                        'PASS'),
        'overall': overall, 'scenarios': scenarios, 'differences': differences,
        'approved_differences': approved_differences,
        'open_differences': open_differences,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--legacy', type=Path, required=True)
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--scenario', action='append', required=True)
    parser.add_argument('--no-oracle', action='store_true')
    args = parser.parse_args()
    left, right = json.loads(args.legacy.read_text()), json.loads(args.target.read_text())
    result = compare_reports(left, right, args.scenario, not args.no_oracle)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2, ensure_ascii=False) + '\n')
    print(json.dumps(result, indent=2, ensure_ascii=False))
    return 0 if result['overall'] == 'PASS' else 2 if result['overall'] == 'BLOCKED' else 1


if __name__ == '__main__':
    raise SystemExit(main())
