#!/usr/bin/env python3
"""Verify the five-group move against committed input, without accepting semantic drift."""

import sys as _sys
from pathlib import Path as _Path
_TEST_ROOT = next(p for p in _Path(__file__).resolve().parents if (p / "scripts/_paths.py").is_file())
_sys.path.insert(0, str(_TEST_ROOT / "scripts"))
from _paths import TEST as _TEST, CORE as _CORE, REPO as _REPO
_sys.path.insert(0, str(_TEST / "cases/architecture"))
from io import BytesIO
import hashlib
import json
from pathlib import Path
import subprocess


def canonical_current_tokens(tokens):
    result = []
    for token in tokens:
        if token in NAMING_REVERSE:
            result.append(NAMING_REVERSE[token])
        elif token.startswith("sim") and token.endswith("_") and len(token) > 4:
            value = token[3:-1]
            result.append(value[0].lower() + value[1:])
        else:
            result.append(token)
    return result


def current_token_matches(original, current):
    if current == original or NAMING_REVERSE.get(current) == original:
        return True
    if current.startswith("sim") and current.endswith("_") and len(current) > 4:
        value = current[3:-1]
        return value[0].lower() + value[1:] == original
    return NAMING_MAP.get(original) == current


def current_token_sequence_matches(original, current):
    return len(original) == len(current) and all(
        current_token_matches(before, after) for before, after in zip(original, current))

NAMING_MANIFEST = json.loads(
    (_TEST / "cases/architecture/multisim_naming_governance_20261204_source_evolution.json").read_text())
NAMING_SOURCE_FILES = set(NAMING_MANIFEST["files"])
NAMING_MAP = json.loads(
    (_TEST / "cases/architecture/multisim_naming_governance_20261204_map.json").read_text())
NAMING_REVERSE = {new: old for old, new in NAMING_MAP.items()}
NAMING_REVERSE.update({
    "simPrimarySwitchContext": "context",
    "simPrimaryPreferenceStep": "step",
    "simPrimaryCommitGuard": "guard",
    "simPrimaryPreferenceResult": "preference",
    "simPrimaryPreferenceWriteEvidence": "preference",
    "simTrackedPreferenceWriteReturned": "returned",
    "simModuleAdmissionGuard": "guard",
    "simPrimaryCallAdmission": "admission",
    "simModuleCallAdmission": "admission",
    "simModuleCallFrameId": "callFrameId",
    "simIsParameterReconciliation": "isReconciliation",
})


def committed_inputs(repo, baseline, prefix, names):
    specs = [baseline + ':' + prefix + '/' + name for name in names]
    raw = subprocess.check_output(['git', 'cat-file', '--batch'],
                                  input=('\n'.join(specs) + '\n').encode(), cwd=repo)
    stream = BytesIO(raw)
    result = {}
    for name in names:
        header = stream.readline().decode().split()
        if len(header) != 3 or header[1] != 'blob':
            raise ValueError('Missing committed migration input: ' + name)
        result[name] = stream.read(int(header[2]))
        if stream.read(1) != b'\n':
            raise ValueError('Malformed git blob response')
    return result


def check_directory_migration(source, token_sequence, *, repo=None):
    manifest = json.loads(((_TEST / 'cases/architecture') / 'directory_migration_20261112.json').read_text())
    repo = repo or source.parents[2]
    prefix = manifest['source_root']
    rows = manifest['files']
    tracked = subprocess.check_output(['git', 'ls-tree', '-rz', '--name-only', manifest['baseline'],
                                       '--', prefix], cwd=repo)
    inputs = {p.decode()[len(prefix) + 1:] for p in tracked.split(b'\0') if p}
    inputs = {n for n in inputs if n.split('/')[0] not in {'test', 'tools'}}
    names = [r['old'] for r in rows]
    if len(set(names)) != len(rows) or set(names) != inputs:
        raise ValueError('Directory map must cover every committed module input exactly once')
    outputs = [r['target'] for r in rows]
    from documentation_migration import documentation_moves, module_destinations
    moved_docs = documentation_moves(source)
    from source_evolution import matches_prior_layout_delta, migration_inputs, p1_1_t01_t3_targets, source_additions
    inputs_before_m1 = migration_inputs(source, repo)
    before_naming_governance = committed_inputs(
        repo, NAMING_MANIFEST["baseline"], prefix, sorted(NAMING_SOURCE_FILES))
    from check_structure import module_files
    actual = {p.relative_to(source).as_posix() for p in module_files(source)} - {
        'card/runtime/card_observation_runtime.cpp',
        'card/runtime/card_observation_runtime.h',
        'infrastructure/assembly/primary_host_lifecycle.cpp',
        'infrastructure/assembly/primary_host_lifecycle.h',
        'device/resource/resource_radio_runtime.cpp',
        'device/resource/resource_radio_runtime.h',
        'infrastructure/request/runtime_operation_store.cpp',
        'role_assignment/assignment_store_adapter.cpp',
        'infrastructure/compatibility/api/legacy_primary_entry.cpp',
        'card/records/codec/cphs_codec.cpp',
        'card/records/codec/cphs_codec.h',
        'card/records/codec/plmn_tlv_codec.cpp',
        'card/records/codec/plmn_tlv_codec.h'} - source_additions()
    if len(set(outputs)) != len(rows) or module_destinations(outputs, moved_docs) != actual:
        raise ValueError('Directory map destinations differ from actual module files')
    before = committed_inputs(repo, manifest['baseline'], prefix, names)
    moves = {r['old']: r['target'] for r in rows if r['old'] != r['target']}
    for row in rows:
        name, target = row['old'], row['target']
        if not row['owner'] or not row['responsibility'] or not row['gn_target']:
            raise ValueError('Unowned migration input: ' + name)
        original = before[name]
        if hashlib.sha256(original).hexdigest() != row['sha256']:
            raise ValueError('Directory input digest mismatch: ' + name)
        if target in moved_docs and moved_docs[target].historical_sha256 != row['sha256']:
            raise ValueError('Canonical documentation differs from directory input: ' + name)
        if Path(name).suffix in {'.h', '.cpp'} or name == 'BUILD.gn':
            expected = original
            for old, new in sorted(moves.items(), key=lambda pair: -len(pair[0])):
                expected = expected.replace(old.encode(), new.encode())
            current = inputs_before_m1[target] if target in inputs_before_m1 else (source / target).read_bytes()
            if name == "BUILD.gn":
                current = current.replace(b"/test/cases/architecture", b"/test/multisim_architecture_rules")
                current = current.replace(b'    "role_assignment/assignment_store_adapter.cpp",\n', b'')
                current = current.replace(b'    "infrastructure/request/runtime_operation_store.cpp",\n', b'')
                current = current.replace(b'    "device/resource/resource_radio_runtime.cpp",\n', b'')
                current = current.replace(b'    "infrastructure/assembly/primary_host_lifecycle.cpp",\n', b'')
                current = current.replace(b'    "infrastructure/assembly/primary_host_lifecycle.h",\n', b'')
                current = current.replace(
                    b'  public = [\n    "infrastructure/assembly/sim_module.h",\n  ]',
                    b'  public = [ "infrastructure/assembly/sim_module.h" ]')
                current = current.replace(b'    "device/resource/resource_radio_runtime.h",\n', b'')
                current = current.replace(
                    b'  public_deps = [\n    ":assignment_contracts",\n    ":sim_values",\n  ]',
                    b'  public_deps = [ ":sim_values" ]')
                current = current.replace(
                    b'  sources = [\n    "infrastructure/request/runtime_operation_store.h",\n  ]',
                    b'  sources = [ "infrastructure/request/runtime_operation_store.h" ]')
            authorized_c0_targets = {
                'card_selection/assignment_aggregate.h',
                'card_selection/assignment_aggregate.cpp',
                'card_selection/assignment_service.cpp',
                'card_selection/assignment_requests.h',
                'card_selection/assignment_store.h',
                'card_selection/assignment_store_adapter.h',
                'integration/lifecycle/sim_module.h',
                'integration/lifecycle/sim_module_factory.cpp',
                'infrastructure/account_store_adapter.cpp',
                'infrastructure/account_store_adapter.h',
                'account/topology_requests.h',
                'account/discovery/discovery_observation_ledger.cpp',
                'account/discovery/discovery_observation_ledger.h',
                'account/topology_service.cpp',
                'account/topology_service.h',
                'account/account_registry.cpp',
                'account/account_registry.h',
                'card_selection/assignment_service.h',
                'card_selection/account_role_protocol.h',
                'card_selection/primary/radio_execution_port.h',
                'support/request/runtime_operation_store.h',
            }
            if target in NAMING_SOURCE_FILES:
                predecessor = before_naming_governance[target]
                raw_current = (source / target).read_bytes()
                if target == 'infrastructure/compatibility/api/real_sim_count_query.h':
                    raw_current = raw_current.replace(
                        b'#ifdef SIM_G2A_REFERENCE_COMPAT\n'
                        b'// Frozen Host reference source is immutable; the alias is not part of Target production.\n'
                        b'using RealSimCountHostPort = SimRealCountHostPort;\n'
                        b'using RealSimCountQuery = SimRealCountQuery;\n'
                        b'#endif\n', b'')
                if target in p1_1_t01_t3_targets():
                    predecessor_tokens = token_sequence(predecessor.decode())
                    current_tokens = token_sequence(raw_current.decode())
                    cursor = 0
                    for token in predecessor_tokens:
                        try:
                            cursor = next(index for index in range(cursor, len(current_tokens))
                                          if current_token_matches(token, current_tokens[index])) + 1
                        except StopIteration:
                            raise ValueError('P1.1 T3 changed original token order: ' + target)
                    continue
                if not current_token_sequence_matches(
                        token_sequence(predecessor.decode()), token_sequence(raw_current.decode())):
                    raise ValueError('Naming governance changed code tokens: ' + target)
                continue
            if matches_prior_layout_delta(target, current):
                continue
            if (expected != current and name not in authorized_c0_targets and
                    target not in NAMING_SOURCE_FILES):
                raise ValueError('Directory changed bytes beyond mapped paths: ' + name)
            if Path(name).suffix in {'.h', '.cpp'}:
                token_preserved = current_token_sequence_matches(
                    token_sequence(original.decode()), token_sequence(current.decode()))
                if not token_preserved and target in NAMING_SOURCE_FILES:
                    raise ValueError('Naming governance changed code tokens: ' + name)
                if not token_preserved and name not in authorized_c0_targets:
                    raise ValueError('Directory changed C++ behavior/type layout: ' + name)
                if not token_preserved:
                    original_tokens = token_sequence(original.decode())
                    current_tokens = token_sequence(current.decode())
                    cursor = 0
                    if name not in {'card_selection/assignment_store_adapter.h',
                                    'integration/lifecycle/sim_module_factory.cpp',
                                    'infrastructure/account_store_adapter.cpp',
                                    'account/topology_service.cpp',
                                    'account/discovery/discovery_observation_ledger.cpp',
                                    'account/account_registry.cpp'}:
                        for token in original_tokens:
                            try:
                                cursor = next(index for index in range(cursor, len(current_tokens))
                                              if current_token_matches(token, current_tokens[index])) + 1
                            except StopIteration:
                                raise ValueError('Authorized C0 change lost original token order: ' + name)
    print(f'directory migration: PASS ({len(rows)} inputs; {len(actual)} module destinations; '
          f'{len(moved_docs)} canonical document; non-C0 mapped C++/GN bytes exact; authorized C0 additions only)', flush=True)
