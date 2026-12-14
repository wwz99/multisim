#!/usr/bin/env python3
"""Check the multisim module boundaries: textual includes, GN ownership and target edges.

This is deliberately a source/target check, not a C++ semantic or production
write-ownership proof. All conditional includes are checked conservatively.
Historical source-evolution replay is closed at the handoff baseline; see
historical_baseline.py and handoff_baseline.json.
"""

import sys as _sys
from pathlib import Path as _Path
_TEST_ROOT = next(p for p in _Path(__file__).resolve().parents if (p / "scripts/_paths.py").is_file())
_sys.path.insert(0, str(_TEST_ROOT / "scripts"))
from _paths import TEST as _TEST, CORE as _CORE, REPO as _REPO
_sys.path.insert(0, str(_TEST / "cases/architecture"))
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import subprocess


ROOT = _CORE
SOURCE = ROOT / "services/multisim"
SUFFIXES = {".h", ".hpp", ".cpp", ".cc", ".cxx"}
CONTRACTS = {"topology_contracts", "assignment_contracts", "runtime_contracts"}
TYPES = {"topology_types", "assignment_types"}
VALUES = {"sim_values", "request_protocol"}

# Explicit semantic boundaries: physical groups do not define layers.
# Files present at the handoff keep their registered target. A later file takes the target that
# lists it in BUILD.gn; the target set itself is closed, so new targets need an architecture change.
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
    """Return the target registered at the handoff for an existing file, or None for a later file."""
    for target, files in SOURCE_GROUPS.items():
        if name in files:
            return target
    return None


def directory_targets(name):
    """Return the targets registered for the nearest ancestor directory that held files at the handoff.

    A later file may only join a target that already owns registered files in that directory, so a
    business source cannot be placed into Assembly or another Owner's target by editing BUILD.gn.
    """
    directory = name.rsplit("/", 1)[0] if "/" in name else ""
    while True:
        found = {target for target, files in SOURCE_GROUPS.items()
                 for registered in files if registered.rsplit("/", 1)[0] == directory or
                 (not directory and "/" not in registered)}
        if found or not directory:
            return found
        directory = directory.rsplit("/", 1)[0] if "/" in directory else ""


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
    if set(targets) - set(SOURCE_GROUPS):
        raise ValueError("Unregistered GN target needs an architecture rule: " +
                         ", ".join(sorted(set(targets) - set(SOURCE_GROUPS))))
    membership = Counter()
    owner = {}
    target_graph = {}
    for target, data in targets.items():
        for name in data["sources"]:
            if name not in files or category(name) not in (None, target):
                raise ValueError(f"GN source misclassified or missing: {target}: {name}")
            if category(name) is None and target not in directory_targets(name):
                raise ValueError(f"New source must join a target that already owns its directory: {target}: {name}")
            membership[name] += 1
            owner[name] = target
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
            if provider not in files or not allowed_edge(owner[name], owner[provider]):
                raise ValueError(f"Forbidden include: {name} -> {provider}")
            user_target, provider_target = owner[name], owner[provider]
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


def check_migration(output=None):
    """Verify the source-evolution history closed at the handoff baseline."""
    from historical_baseline import verify
    return verify(_REPO, output)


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
