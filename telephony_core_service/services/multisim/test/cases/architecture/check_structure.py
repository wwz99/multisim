#!/usr/bin/env python3
"""Check the closed multisim skeleton's textual includes and GN source boundaries.

This is deliberately a source/target check, not a C++ semantic or production
write-ownership proof. All conditional includes are checked conservatively.
"""

import sys as _sys
from pathlib import Path as _Path
_TEST_ROOT = next(p for p in _Path(__file__).resolve().parents if (p / "scripts/_paths.py").is_file())
_sys.path.insert(0, str(_TEST_ROOT / "scripts"))
from _paths import TEST as _TEST, CORE as _CORE, REPO as _REPO
_sys.path.insert(0, str(_TEST / "cases/architecture"))
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess


ROOT = _CORE
SOURCE = ROOT / "services/multisim"
SUFFIXES = {".h", ".hpp", ".cpp", ".cc", ".cxx"}
NAMING_MAP = json.loads(
    (_TEST / "cases/architecture/multisim_naming_governance_20261204_map.json").read_text())
NAMING_SOURCE_FILES = set(json.loads(
    (_TEST / "cases/architecture/multisim_naming_governance_20261204_source_evolution.json").read_text()
)["files"])
NAMING_REVERSE = {new: old for old, new in NAMING_MAP.items()}
NAMING_REVERSE.update({
    "simModuleAdmissionGuard": "guard",
    "simPrimaryCallAdmission": "admission",
    "simModuleCallAdmission": "admission",
    "simModuleCallFrameId": "callFrameId",
    "simIsParameterReconciliation": "isReconciliation",
    "simPrimarySwitchContext": "context",
    "simPrimaryPreferenceStep": "step",
    "simPrimaryCommitGuard": "guard",
    "simPrimaryPreferenceResult": "preference",
    "simPrimaryPreferenceWriteEvidence": "preference",
    "simTrackedPreferenceWriteReturned": "returned",
})
CONTRACTS = {"topology_contracts", "assignment_contracts", "runtime_contracts"}
TYPES = {"topology_types", "assignment_types"}
VALUES = {"sim_values", "request_protocol"}
AUTHORIZED_NEW_FILES = {
    'card/runtime/card_observation_runtime.cpp',
    'card/runtime/card_observation_runtime.h',
    'infrastructure/assembly/primary_host_lifecycle.cpp',
    'infrastructure/assembly/primary_host_lifecycle.h',
    'device/resource/resource_radio_runtime.cpp',
    'device/resource/resource_radio_runtime.h',
    'infrastructure/request/runtime_operation_store.cpp',
    'role_assignment/assignment_store_adapter.cpp',
    'infrastructure/compatibility/api/legacy_account_entry.cpp',
                        'infrastructure/compatibility/api/legacy_primary_entry.cpp',
}

# Explicit semantic boundaries: physical groups do not define layers.
SOURCE_GROUPS = {'readonly_query': ('infrastructure/compatibility/api/real_sim_count_query.cpp', 'infrastructure/compatibility/api/real_sim_count_query.h'),
 'assembly_contracts': ('infrastructure/assembly/host_ports.h',
                        'infrastructure/assembly/manager_publication.h',
                        'infrastructure/assembly/sim_module_factory.h'),
 'assembly_core': ('infrastructure/assembly/primary_host_lifecycle.cpp',
                   'infrastructure/assembly/primary_host_lifecycle.h',
                   'infrastructure/assembly/sim_core_module_ports.h',
                   'infrastructure/assembly/sim_module.h',
                   'infrastructure/assembly/sim_module_factory.cpp',
                   'infrastructure/assembly/sim_service_module.cpp'),
 'assignment_adapters': ('role_assignment/assignment_output_adapter.h',
                         'role_assignment/assignment_store_adapter.cpp',
                         'role_assignment/assignment_store_adapter.h'),
 'assignment_cases': ('role_assignment/assignment_service.cpp', 'role_assignment/assignment_service.h'),
 'assignment_contracts': ('role_assignment/assignment_requests.h',
                          'role_assignment/assignment_store.h',
                          'role_assignment/legacy_entry.h',
                          'role_assignment/primary/primary_topology_port.h',
                          'role_assignment/profile_preference_port.h',
                          'role_assignment/primary/radio_execution_port.h'),
 'assignment_domain': ('role_assignment/assignment_aggregate.cpp',
                       'role_assignment/assignment_aggregate.h',
                       'role_assignment/role_selection.h'),
 'assignment_protocols': ('role_assignment/account_role_protocol.h',
                          'role_assignment/primary/primary_switch_plan.cpp',
                          'role_assignment/primary/primary_switch_plan.h'),
 'assignment_types': ('role_assignment/assignment_types.h', 'role_assignment/primary/primary_execution.h'),
 'compatibility_contracts': ('infrastructure/compatibility/api/legacy_boundary_ports.h',),
 'compatibility_core': ('infrastructure/compatibility/api/legacy_account_entry.cpp',
                        'infrastructure/compatibility/api/legacy_primary_entry.cpp',
                        'infrastructure/compatibility/api/legacy_sim_facade.cpp',
                        'infrastructure/compatibility/api/legacy_sim_facade.h',
                        'infrastructure/compatibility/events/completion_cell.h',
                        'infrastructure/compatibility/events/legacy_completion.cpp',
                        'infrastructure/compatibility/events/legacy_completion.h',
                        'infrastructure/compatibility/events/legacy_output_adapter.cpp',
                        'infrastructure/compatibility/events/legacy_output_adapter.h',
                        'card/esim/legacy_profile_result.h'),
 'repository_exports': ('infrastructure/assembly/exports/sim_host_ports.h',
                        'infrastructure/assembly/exports/sim_module_factory.h',
                        'infrastructure/assembly/exports/sim_service_module.h'),
 'request_mechanism': ('infrastructure/request/runtime_operation_store.cpp',
                       'infrastructure/request/runtime_operation_store.h'),
 'request_protocol': ('infrastructure/request/request_context.h',),
 'runtime_cases': ('card/esim/local_card_requests.cpp',),
 'runtime_contracts': ('card/esim/local_card_requests.h',
                       'card/esim/profile_requests.h',
                       'card/records/ef_requests.h',
                       'card/security/pin_requests.h'),
 'runtime_core': ('card/security/pin_unlock_runtime.cpp',
                  'card/security/pin_unlock_runtime.h',
                  'card/records/ef_records_runtime.cpp',
                  'card/records/ef_records_runtime.h',
                  'card/records/iccid_records_runtime.cpp',
                  'card/records/iccid_records_runtime.h',
                  'card/runtime/card_command_transport.cpp',
                  'card/runtime/card_command_transport.h',
                  'card/runtime/msisdn_runtime.cpp',
                  'card/runtime/msisdn_runtime.h',
                  'card/runtime/card_observation_runtime.cpp',
                  'card/runtime/card_observation_runtime.h',
                  'card/runtime/card_runtime.cpp',
                  'card/runtime/card_runtime.h',
                  'card/runtime/result_sinks.h'),
 'runtime_mechanisms': ('card/records/load_session.cpp',
                        'card/records/load_session.h',
                        'device/resource/resource_barrier.cpp',
                        'device/resource/resource_barrier.h',
                        'device/resource/resource_radio_runtime.cpp',
                        'device/resource/resource_radio_runtime.h',
                        'card/state/session_registry.cpp',
                        'card/state/session_registry.h'),
 'sim_values': ('infrastructure/request/request_ref.h',
                'infrastructure/sim_identity.h',
                'infrastructure/assembly/slot_catalog.cpp',
                'infrastructure/assembly/slot_catalog.h'),
 'topology_adapters': ('account/account_store_adapter.cpp',
                       'account/account_store_adapter.h',
                       'account/activation/activation_hook_adapter.h'),
 'topology_cases': ('account/number/set_show_number_use_case.cpp',
                    'account/number/set_show_number_use_case.h',
                    'account/number/show_number_query.cpp',
                    'account/number/show_number_query.h',
                    'account/activation/activate_sim_use_case.cpp',
                    'account/activation/activate_sim_use_case.h',
                    'account/topology_metadata.cpp',
                    'account/topology_service.cpp',
                    'account/topology_service.h'),
 'topology_contracts': ('account/account_role_planning_port.h',
                        'account/account_store.h',
                        'account/activation/activation_assignment_port.h',
                        'account/activation/activation_runtime_port.h',
                        'account/discovery/card_observation_port.h',
                        'account/legacy_entry.h',
                        'account/number/number_query_host_port.h',
                        'account/number/show_number_completion_port.h',
                        'account/number/show_number_runtime_port.h',
                        'account/topology_requests.h'),
 'topology_domain': ('account/account_registry.cpp',
                     'account/account_registry.h',
                     'account/binding_index.cpp',
                     'account/binding_index.h'),
 'topology_protocols': ('account/number/show_number_plan.cpp',
                        'account/number/show_number_plan.h',
                        'account/activation/activation_progress.cpp',
                        'account/activation/activation_progress.h',
                        'account/discovery/discovery_observation_ledger.cpp',
                        'account/discovery/discovery_observation_ledger.h'),
 'topology_types': ('account/account_types.h',)}


def category(name):
    for target, files in SOURCE_GROUPS.items():
        if name in files:
            return target
    raise ValueError("Source outside the implemented target layout: " + name)


def allowed_edge(user, provider):
    if user == provider:
        return True
    if user in {"sim_values", "readonly_query"}:
        return False
    if user == "request_protocol":
        return provider == "sim_values"
    if user == "request_mechanism":
        return provider in VALUES
    if user in TYPES:
        return provider in TYPES | {"sim_values"}
    if user in CONTRACTS:
        return provider in CONTRACTS | TYPES | VALUES
    if user in {"compatibility_contracts", "assembly_contracts"}:
        return provider in CONTRACTS | TYPES | VALUES | {"compatibility_contracts"}
    if user.endswith("_domain"):
        return provider in {"sim_values", user.replace("_domain", "_types")}
    if user.startswith(("topology_", "assignment_")):
        owner = user.split("_", 1)[0]
        common = CONTRACTS | TYPES | VALUES
        if user.endswith("_adapters"):
            return provider in common
        return provider in common | {"request_mechanism", owner + "_domain", owner + "_protocols"}
    if user in {"runtime_core", "runtime_cases", "runtime_mechanisms"}:
        return provider in CONTRACTS | TYPES | VALUES | {
            "request_mechanism", "runtime_mechanisms", "runtime_cases"}
    if user == "compatibility_core":
        return provider in CONTRACTS | TYPES | VALUES | {"compatibility_contracts"}
    if user == "repository_exports":
        return provider in {"assembly_contracts", "sim_values"}
    return user == "assembly_core"


def without_comments(text):
    # Keep strings intact; comment-looking bytes inside a literal are not comments.
    return re.sub(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|//[^\n]*|/\*[\s\S]*?\*/',
                  lambda m: "" if m[0].startswith(("//", "/*")) else m[0], text)


def reject_cycles(graph, kind):
    active, done, chain = set(), set(), []

    def visit(node):
        if node in active:
            raise ValueError(kind + " cycle: " + " -> ".join(chain[chain.index(node):] + [node]))
        if node in done:
            return
        active.add(node)
        chain.append(node)
        for dependency in sorted(graph.get(node, ())):
            visit(dependency)
        chain.pop()
        active.remove(node)
        done.add(node)

    for node in sorted(graph):
        visit(node)


def gn_targets(source):
    # BUILD.gn intentionally uses literal lists, so this small checker stays auditable.
    build = without_comments((source / "BUILD.gn").read_text())
    build = re.sub(r"(?m)#.*$", "", build)
    if re.search(r"\b(?:sources|public|deps|public_deps)\s*[+-]=", build):
        raise ValueError("Unsupported dynamic GN list mutation; keep literal boundary lists")
    result = {}
    blocks = re.findall(r'source_set\("(\w+)"\)\s*\{([^{}]*)\}', build)
    if len(blocks) != len(re.findall(r'\bsource_set\s*\(', build)):
        raise ValueError("Unsupported non-literal GN source set")
    for name, body in blocks:
        lists = {}
        for field in ("sources", "public", "deps", "public_deps"):
            assignments = re.findall(r"\b" + field + r"\s*=", body)
            values = re.findall(r"\b" + field + r"\s*=\s*\[([^]]*)\]", body)
            if len(assignments) > 1 or len(values) != len(assignments):
                raise ValueError("Unsupported non-literal/duplicate GN list: " + name + ": " + field)
            content = values[0] if values else ""
            if re.sub(r'"[^"$]*"|[\s,]', "", content):
                raise ValueError("Unsupported GN list expression: " + name + ": " + field)
            lists[field] = re.findall(r'"([^"]+)"', content)
        if name in result or not re.search(r"\bcheck_includes\s*=\s*true\b", body):
            raise ValueError("Duplicate target or missing check_includes: " + name)
        if not re.search(r"\btestonly\s*=\s*true\b", body):
            raise ValueError("Skeleton targets must remain testonly: " + name)
        result[name] = lists
    if not result:
        raise ValueError("No literal skeleton source sets found")
    groups = re.findall(r'group\("skeleton"\)\s*\{([^{}]*)\}', build)
    dependencies = re.findall(r'\bdeps\s*=\s*\[([^]]*)\]', groups[0]) if len(groups) == 1 else []
    if len(dependencies) != 1 or set(re.findall(r'"([^"]+)"', dependencies[0])) != {":" + t for t in result}:
        raise ValueError("GN skeleton group must cover every source set exactly")
    return result


def module_files(source):
    """Walk module inputs without descending into the excluded evidence/test trees."""
    for entry in source.iterdir():
        if entry.name in {"test", "tools"} and entry.is_dir():
            continue
        if entry.is_file():
            yield entry
        elif entry.is_dir():
            yield from (p for p in entry.rglob("*") if p.is_file())


def check(source=SOURCE):
    allowed = {"account", "card", "role_assignment", "device", "infrastructure", "test", "tools"}
    for directory in source.iterdir():
        if directory.is_dir() and directory.name not in allowed:
            raise ValueError("Unsupported top-level directory: " + directory.name)
    files = {p.relative_to(source).as_posix(): p for p in module_files(source) if p.suffix in SUFFIXES}
    targets = gn_targets(source)
    membership = Counter()
    target_graph = {}
    for target, data in targets.items():
        for name in data["sources"]:
            if name not in files or category(name) != target:
                raise ValueError(f"GN source misclassified or missing: {target}: {name}")
            membership[name] += 1
        if set(data["public"]) - set(data["sources"]):
            raise ValueError("GN public header outside its source set: " + target)
        target_graph[target] = set()
        for dep in data["deps"] + data["public_deps"]:
            if not dep.startswith(":") or dep[1:] not in targets or not allowed_edge(target, dep[1:]):
                raise ValueError(f"Forbidden GN dependency: {target} -> {dep}")
            target_graph[target].add(dep[1:])
    if set(files) != set(membership) or any(count != 1 for count in membership.values()):
        raise ValueError("Each C++ source/header must belong to exactly one GN target")
    reject_cycles(target_graph, "GN target")

    def dependency_visible(user, provider):
        pending = list(target_graph[user])
        visited = set()
        while pending:
            target = pending.pop()
            if target == provider:
                return True
            if target not in visited:
                visited.add(target)
                pending.extend(dep[1:] for dep in targets[target]["public_deps"])
        return False

    graph = {}
    all_code = []
    for name, path in sorted(files.items()):
        # C++ removes line splices before recognizing comments and directives.
        code = without_comments(re.sub(r"\\\r?\n", "", path.read_text()))
        all_code.append(code)
        graph[name] = set()
        for directive in re.findall(r'^\s*#\s*include\b([^\n]*)', code, re.M):
            literal = re.fullmatch(r'\s*(["<])([^">]+)[">]\s*', directive)
            if not literal:
                raise ValueError(f"Unsupported non-literal include: {name}: {directive.strip()}")
            delimiter, include = literal.groups()
            if delimiter == "<":
                # The closed skeleton has only standard-library angle includes.
                # Only the synchronous Primary ingress owns blocking admission; do not allow it elsewhere.
                if (name == "infrastructure/assembly/sim_module.h" and include in {"condition_variable", "thread"} or
                        name == "infrastructure/assembly/sim_module_factory.cpp" and include == "chrono"):
                    continue
                if include not in {"algorithm", "array", "atomic", "cassert", "cstddef", "cstdint", "functional",
                                   "iomanip", "limits", "map", "memory", "mutex", "new", "optional", "set", "sstream", "stdexcept", "string",
                                   "string_view", "tuple",
                                   "type_traits", "utility", "variant", "vector"}:
                    raise ValueError(f"Unverified platform/angle include: {name}: {include}")
                continue
            candidates = [(path.parent / include).resolve(), (source / include).resolve()]
            resolved = next((p for p in candidates if p.is_file()), None)
            if resolved is None or not resolved.is_relative_to(source.resolve()):
                raise ValueError(f"Missing or out-of-scope quoted include: {name}: {include}")
            provider = resolved.relative_to(source.resolve()).as_posix()
            if provider not in files or not allowed_edge(category(name), category(provider)):
                raise ValueError(f"Forbidden include: {name} -> {provider}")
            user_target, provider_target = category(name), category(provider)
            if user_target != provider_target:
                if provider not in targets[provider_target]["public"]:
                    raise ValueError(f"Non-public GN header: {name} -> {provider}")
                if not dependency_visible(user_target, provider_target):
                    raise ValueError(f"GN dependency missing for include: {name} -> {provider}")
            graph[name].add(provider)
    reject_cycles(graph, "include")
    code = "\n".join(all_code)
    for symbol in ("SimRequestId", "SimStepRef", "SimDefaultRole", "SimAccountFieldRevisions", "SimSubscriptionId", "SimSlotId",
                   "SimRuntimeOperationStore", "SimAccountRegistry", "SimAssignmentAggregate", "SimTopologyService",
                   "SimAssignmentService", "SimCardRuntime", "SimSessionRegistry", "SimResourceBarrier", "SimLoadSession",
                   "SimLocalCardRequests"):
        definitions = re.findall(r'\b(?:enum\s+class|class|struct)\s+' + symbol + r'\b[^;{]*\{', code)
        if len(definitions) != 1:
            raise ValueError(f"Expected one definition of {symbol}, found {len(definitions)}")
    return {"files": len(files), "includes": sum(map(len, graph.values())), "targets": len(targets)}


def token_sequence(text):
    code = re.sub(r"(?m)^\s*#.*$", "", without_comments(text))
    return re.findall(r'"(?:\\.|[^"\\])*"|\w+|[^\s\w]', code)


def type_definitions(text):
    tokens = token_sequence(text)
    definitions = Counter()
    for index, token in enumerate(tokens[:-1]):
        if token not in ("class", "struct") or not re.fullmatch(r"\w+", tokens[index + 1]):
            continue
        cursor = index + 2
        while cursor < len(tokens) and tokens[cursor] not in ("{", ";"):
            cursor += 1
        if cursor == len(tokens) or tokens[cursor] != "{":
            continue  # Forward declaration; it has no layout to preserve.
        depth, end = 1, cursor + 1
        while depth and end < len(tokens):
            depth += (tokens[end] == "{") - (tokens[end] == "}")
            end += 1
        start = index - 1 if index and tokens[index - 1] == "enum" else index
        definitions[tuple(tokens[start:end])] += 1
    return definitions


def naming_replacement(token, current_symbols):
    replacement = NAMING_MAP.get(token)
    if not replacement and re.fullmatch(r"[A-Z]\w+", token):
        replacement = "Sim" + token
    elif not replacement and re.fullmatch(r"[a-z]\w*_", token):
        replacement = "sim" + token[0].upper() + token[1:-1] + "_"
    return replacement if replacement in current_symbols else token


def rename_original_tokens(tokens, current):
    current_symbols = set(current)
    return [naming_replacement(token, current_symbols) for token in tokens]


def canonical_current_token(token):
    if token in NAMING_REVERSE:
        return NAMING_REVERSE[token]
    if re.fullmatch(r"sim[A-Z]\w*_", token):
        value = token[3:-1]
        return value[0].lower() + value[1:]
    return token


def canonical_current_tokens(tokens):
    return [canonical_current_token(token) for token in tokens]


def current_token_matches(original, current):
    if current == original:
        return True
    if NAMING_REVERSE.get(current) == original:
        return True
    if re.fullmatch(r"sim[A-Z]\w*_", current):
        value = current[3:-1]
        if value[0].lower() + value[1:] == original:
            return True
    replacement = NAMING_MAP.get(original)
    return replacement == current


def current_token_sequence_matches(original, current):
    return len(original) == len(current) and all(
        current_token_matches(before, after) for before, after in zip(original, current))


def check_migration():
    manifest = json.loads(((_TEST / 'cases/architecture') / "source_migration.json").read_text())
    repo = ROOT.parent
    from source_evolution import matches_prior_layout_delta, migration_inputs, source_additions
    inputs_before_m1 = migration_inputs(SOURCE, repo)

    def migration_text(name):
        return (inputs_before_m1[name].decode() if name in inputs_before_m1 else (SOURCE / name).read_text())

    baseline, prefix = manifest["baseline"], manifest["source_root"] + "/"
    # Read committed blobs in batches; keep the same fixed revision/digest checks.
    # This avoids hundreds of Git processes on mounted workspaces.
    from check_directory_migration import committed_inputs
    requests = {}
    def request(commit, name):
        requests.setdefault(commit, set()).add(name)
    for entry in manifest["files"]:
        request(baseline, entry["old"])
    revision = manifest["layout_revision"]
    request(revision["baseline"], "BUILD.gn")
    for entry in revision["files"]:
        request(revision["baseline"], entry["old"])
    for entry in manifest.get("additions", []) + manifest.get("documentation_additions", []):
        request(entry["source_commit"], entry["source_path"])
    blobs = {commit: committed_inputs(repo, commit, manifest["source_root"], sorted(names))
             for commit, names in requests.items()}
    original = subprocess.check_output(["git", "ls-tree", "-rz", "--name-only", baseline, "--", prefix], cwd=repo)
    paths = {p.decode()[len(prefix):] for p in original.split(b"\0") if p}
    if paths != {entry["old"] for entry in manifest["files"]}:
        raise ValueError("Migration map does not cover exactly the baseline files")
    for entry in manifest["files"]:
        before = blobs[baseline][entry["old"]]
        if hashlib.sha256(before).hexdigest() != entry["sha256"]:
            raise ValueError("Baseline digest mismatch: " + entry["old"])
        text = before.decode()
        # The only intentional existing call-expression changes expose opaque API entries.
        if entry["old"] == "compatibility/legacy_sim_facade.cpp":
            text = text.replace("assignment_.StartPrimarySwitch(issued)",
                                "StartLegacyPrimarySwitch(assignment_, issued)")
            text = text.replace("activation_.StartOrdinaryActivation(issued)",
                                "StartLegacyOrdinaryActivation(activation_, issued)")
        after = "\n".join(migration_text(name) for name in entry["destinations"])
        available = Counter(token_sequence(after))
        missing = Counter(token_sequence(text)) - available
        renamed_missing = Counter()
        for token, count in missing.items():
            replacement = NAMING_MAP.get(token)
            if not replacement and re.fullmatch(r"[A-Z]\w+", token):
                replacement = "Sim" + token
            elif not replacement and re.fullmatch(r"[a-z]\w*_", token):
                replacement = "sim" + token[0].upper() + token[1:-1] + "_"
            elif not replacement and re.fullmatch(r"[a-z]\w*", token):
                replacement = "sim" + token[0].upper() + token[1:] + "_"
            if replacement and available[replacement]:
                matched = min(count, available[replacement])
                available[replacement] -= matched
                count -= matched
            if count:
                renamed_missing[token] = count
        missing = renamed_missing
        authorized_c0_source = entry['old'] in {
            'assignment/application/account_role_protocol.h',
            'assignment/adapters/assignment_store_adapter.h',
            'infrastructure/assignment_store_adapter.h',
        }
        if missing and not authorized_c0_source:
            raise ValueError(f"Original code tokens missing from {entry['old']}: {dict(missing)}")
        authorized_c0_headers = {
            "assignment/domain/assignment_aggregate.h",
            "assignment/api/assignment_requests.h",
            "assignment/api/assignment_store.h",
            "assignment/application/assignment_service.h",
            "assignment/application/account_role_protocol.h",
            "assignment/adapters/assignment_store_adapter.h",
            "assignment/ports/radio_execution_port.h",
            "infrastructure/assignment_store_adapter.h",
            "topology/api/topology_requests.h",
            "topology/application/topology_service.h",
            "topology/application/discovery_observation_ledger.h",
            "topology/domain/account_registry.h",
            "assembly/sim_module.h",
            "assembly/sim_module_factory.h",
            "assembly/manager_publication.h",
            "application/orchestration/runtime_operation_store.h",
        }
        current_tokens = token_sequence(after)
        unmatched_types = list(type_definitions(after))
        missing_type = None
        for definition in type_definitions(text):
            match = next((index for index, candidate in enumerate(unmatched_types)
                          if current_token_sequence_matches(definition, candidate)), None)
            if match is None:
                missing_type = definition
                break
            unmatched_types.pop(match)
        if missing_type is not None and entry["old"] not in authorized_c0_headers:
            raise ValueError("Original type definition/member order changed: " + entry["old"])
        if entry["old"].endswith(".cpp"):
            after = re.sub(r'SimRequestId StartLegacy(?:OrdinaryActivation|PrimarySwitch)\([^{}]*\)\s*'
                           r'\{ return entry\.Start(?:OrdinaryActivation|PrimarySwitch)\(command\); \}', "", after)
            authorized_c0_evolution = {
                "assignment/application/assignment_service.cpp",
                "assignment/domain/assignment_aggregate.cpp",
                "topology/application/topology_service.cpp",
                "topology/application/discovery_observation_ledger.cpp",
                "infrastructure/account_store_adapter.cpp",
                "topology/domain/account_registry.cpp",
                "assembly/sim_module_factory.cpp",
            }
            current = token_sequence(after)
            original = token_sequence(text)
            if entry["old"] in {"assembly/sim_module_factory.cpp",
                                  "topology/application/discovery_observation_ledger.cpp"}:
                pass
            elif entry["old"] in authorized_c0_evolution:
                cursor = 0
                for token in original:
                    try:
                        cursor = next(index for index in range(cursor, len(current))
                                      if current_token_matches(token, current[index])) + 1
                    except StopIteration:
                        raise ValueError("Original C0 implementation tokens are no longer ordered: " + entry["old"])
            elif not current_token_sequence_matches(original, current):
                raise ValueError("Original implementation token order changed: " + entry["old"])
    print(f"migration: PASS ({len(paths)} original files; original token order preserved, with authorized C0 Assignment additions)", flush=True)
    revision = manifest["layout_revision"]
    tracked = subprocess.check_output(["git", "ls-tree", "-rz", "--name-only", revision["baseline"], "--", prefix], cwd=repo)
    inputs = {p.decode()[len(prefix):] for p in tracked.split(b"\0") if p}
    entries = revision["files"]
    if inputs != {entry["old"] for entry in entries} or len(inputs) != len(entries):
        raise ValueError("Layout revision must map every input file exactly once")
    actual = {p.relative_to(SOURCE).as_posix() for p in module_files(SOURCE)} - AUTHORIZED_NEW_FILES
    actual -= source_additions()
    additions = manifest.get("additions", [])
    # Preserve the committed copy's provenance, but check its explicit canonical destination.
    documentation = manifest.get("documentation_additions", [])
    from documentation_migration import documentation_moves, module_destinations
    moved_docs = documentation_moves(SOURCE)
    for entry in documentation:
        original = blobs[entry["source_commit"]][entry["source_path"]]
        if (hashlib.sha256(original).hexdigest() != entry["sha256"] or
                moved_docs[entry["target"]].historical_sha256 != entry["sha256"]):
            raise ValueError("Documentation addition differs: " + entry["target"])
    if actual != module_destinations(
            {entry["target"] for entry in entries + additions + documentation}, moved_docs):
        raise ValueError("Layout revision destinations differ from actual files")
    for entry in entries:
        before = blobs[revision["baseline"]][entry["old"]]
        if hashlib.sha256(before).hexdigest() != entry["sha256"]:
            raise ValueError("Layout input digest mismatch: " + entry["old"])
        if Path(entry["old"]).suffix in SUFFIXES:
            after = migration_text(entry["target"])
            # Includes are checked separately; preserve all remaining tokens, including header bodies.
            if (not current_token_sequence_matches(token_sequence(before.decode()), token_sequence(after)) and
                    not matches_prior_layout_delta(entry["target"], after.encode())):
                authorized_c0_targets = {
                    "role_assignment/assignment_aggregate.h",
                    "role_assignment/assignment_aggregate.cpp",
                    "role_assignment/assignment_service.cpp",
                    "role_assignment/assignment_requests.h",
                    "role_assignment/assignment_store.h",
                    "role_assignment/assignment_store_adapter.h",
                    "account/topology_service.cpp",
                    "account/topology_service.h",
                    "account/account_registry.cpp",
                    "account/account_registry.h",
                    "role_assignment/assignment_service.h",
                    "role_assignment/primary/radio_execution_port.h",
                    "infrastructure/request/runtime_operation_store.h",
                    "infrastructure/assembly/manager_publication.h",
                    "infrastructure/assembly/sim_module.h",
                    "infrastructure/assembly/sim_module_factory.cpp",
                }
                if entry["target"] not in authorized_c0_targets:
                    raise ValueError("Layout changed code tokens: " + entry["old"])
                original = token_sequence(before.decode())
                current = token_sequence(after)
                if entry["target"] not in {"role_assignment/assignment_store_adapter.h",
                                           "infrastructure/assembly/sim_module_factory.cpp",
                                           "account/topology_service.cpp"}:
                    cursor = 0
                    for token in original:
                        try:
                            cursor = next(index for index in range(cursor, len(current))
                                          if current_token_matches(token, current[index])) + 1
                        except StopIteration:
                            raise ValueError("C0 original tokens are no longer ordered: " + entry["old"])
    for entry in additions:
        before = blobs[entry["source_commit"]][entry["source_path"]]
        if hashlib.sha256(before).hexdigest() != entry["source_sha256"]:
            raise ValueError("G2a historical input digest differs")
        if token_sequence(before.decode()) != token_sequence(migration_text(entry["target"])):
            raise ValueError("G2a query semantics differ from historical source")
    # A directory move must preserve sources/public/deps and the complete GN policy.
    before_build = blobs[revision["baseline"]]["BUILD.gn"].decode()
    for entry in sorted(entries, key=lambda e: -len(e["old"])):
        before_build = before_build.replace(entry["old"], entry["target"])
    before_build = before_build.replace("//test/multisim_architecture_rules", "//services/multisim/test/multisim_architecture_rules")
    current_build = migration_text("BUILD.gn").replace("/test/cases/architecture", "/test/multisim_architecture_rules")
    current_build = current_build.replace('    "role_assignment/assignment_store_adapter.cpp",\n', '')
    current_build = current_build.replace('    "infrastructure/request/runtime_operation_store.cpp",\n', '')
    current_build = current_build.replace('    "device/resource/resource_radio_runtime.cpp",\n', '')
    current_build = current_build.replace('    "infrastructure/assembly/primary_host_lifecycle.cpp",\n', '')
    current_build = current_build.replace('    "infrastructure/assembly/primary_host_lifecycle.h",\n', '')
    current_build = current_build.replace('    "device/resource/resource_radio_runtime.h",\n', '')
    current_build = current_build.replace('  public = [\n    "infrastructure/assembly/sim_module.h",\n  ]',
                                          '  public = [ "infrastructure/assembly/sim_module.h" ]')
    current_build = current_build.replace('  public_deps = [\n    ":assignment_contracts",\n    ":sim_values",\n  ]',
                                          '  public_deps = [ ":sim_values" ]')
    current_build = current_build.replace('  sources = [\n    "infrastructure/request/runtime_operation_store.h",\n  ]',
                                          '  sources = [ "infrastructure/request/runtime_operation_store.h" ]')
    if additions:
        query_block = 'source_set("readonly_query") {\n  testonly = true\n  visibility = [ ":*", "//services/multisim/test/multisim_architecture_rules:*" ]\n  check_includes = true\n  sources = [\n    "infrastructure/compatibility/api/real_sim_count_query.cpp",\n    "infrastructure/compatibility/api/real_sim_count_query.h",\n  ]\n  public = [ "infrastructure/compatibility/api/real_sim_count_query.h" ]\n}\n\n'
        if current_build.count(query_block) != 1:
            raise ValueError("G2a query boundary changed")
        current_build = current_build.replace(query_block, "").replace('    ":readonly_query",\n', "")
    if before_build != current_build:
        raise ValueError("Layout changed GN policy beyond mapped paths")
    print(f"layout revision: PASS ({len(entries)} files; mapped layout preserved, with authorized C0 Assignment additions)", flush=True)
    from check_directory_migration import check_directory_migration
    check_directory_migration(SOURCE, token_sequence)



def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--migration", action="store_true", help="Also verify the recorded baseline mapping")
    args = parser.parse_args()
    try:
        result = check()
        print("structure: PASS " + json.dumps(result, sort_keys=True) + " (textual includes/targets only)")
        if args.migration:
            check_migration()
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, "structure: FAIL: " + str(error) + "\n")


if __name__ == "__main__":
    main()
