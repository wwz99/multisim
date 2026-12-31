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
from functools import lru_cache

from check_library_use import include_finding, refusal, unreadable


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
                  'card/records/files/sim_ef_path_router.cpp',
                  'card/records/files/sim_ef_path_router.h',
                  'card/records/files/sim_transparent_io_runner.cpp',
                  'card/records/files/sim_transparent_io_runner.h',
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
                        'card/state/session_registry.h',
                        'card/stk/stk_command_runtime.cpp',
                        'card/stk/stk_command_runtime.h',
                        'card/stk/stk_event_runtime.cpp',
                        'card/stk/stk_event_runtime.h'),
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


# Multi-card count and slot rules for Target production code. Each rule names one way a fixed card,
# slot, Port or activation count enters production logic: a Legacy slot/count macro, a count-named
# constant, a slot value written as a literal, dense identity arithmetic, a Legacy capacity measure
# read outside the catalog, or a card-count comparison with a literal. The rules match only names
# that state a card, slot or activation count (for example activeSimCount, maxSlots, slots.size() or
# simLegacySlotId_); other sizes, retries, Port indexes and map keys stay free. The digits 2, 3 and 4
# are not banned as such. The scan is textual: it cannot prove that a computed value is not a hidden
# fixed count, so behaviour stays covered by the multi-card parameterized tests.
_CARD_WORDS = r"(?i:slot|card|endpoint|account|active|port|profile|modem|occupant|subscription|euicc|sim)"
# Num and Number are left out after a card word: portNumber or slotNum name an index, not a count.
_COUNT_WORDS = r"(?i:count|units|capacity|limit|max)"
_COMPARE = r"(?:==|!=|<=|>=|<|>)"
# An identifier or getter whose name ends in a card word next to a count word, in either order.
_CARD_COUNT_NAME = (r"\b\w*?(?:" + _CARD_WORDS + r"[sS]?_?" + _COUNT_WORDS + r"|(?i:max|num|count)_?" +
                    _CARD_WORDS + r")[sS]?_?(?!\w)(?:\s*\(\s*\))?")
# A collection of cards, slots or activations: a plural card word, or a map keyed by one.
_CARD_COLLECTION = (r"\b\w*?(?:" + _CARD_WORDS + r"s|(?i:member|binding|session)s|(?i:by|per)" + _CARD_WORDS +
                    r")_?\s*(?:\.|->)\s*size\s*\(\s*\)")
_SLOT_NAME = r"[\w.>-]*[sS]lot(?:Id)?_?(?!\w)"
_LEGACY_ID = r"[\w.>-]*simLegacy(?:Slot|Sim)Id_"
MULTI_CARD_RULES = (
    ("Legacy slot/count macro", re.compile(
        r"\b(?:SIM_SLOT_COUNT\w*|DUAL_SLOT_COUNT|MAX_SLOT_COUNT|DEFAULT_SLOT_COUNT|SIM_SLOT_[0-9]\w*|"
        r"SLOT_ID_[0-9]\w*|SIM_SLOT_ID_[0-9]\w*|VSIM_SLOT_ID|THREE_MODEMS|MAX_SIM_COUNT\w*)\b")),
    ("count-named constant", re.compile(
        r"\b[A-Z][A-Z0-9_]*(?:SLOT|SIM|CARD|MODEM|PORT|PROFILE|ACTIVE)S?_(?:COUNT|NUM|NUMBER|MAX|LIMIT|CAPACITY)\b|"
        r"\bMAX_[A-Z0-9_]*(?:SLOT|SIM|CARD|MODEM|PORT|PROFILE|ACTIVE)S?\b")),
    ("slot literal", re.compile(
        r"\bSimSlotId\s*(?:\w+\s*)?[{(]\s*[1-9]|\b" + _SLOT_NAME + r"\s*" + _COMPARE + r"\s*[1-9]|"
        r"\b[1-9]\d*\s*" + _COMPARE + r"\s*" + _SLOT_NAME)),
    ("dense identity arithmetic", re.compile(
        r"\b" + _LEGACY_ID + r"\s*[-+]\s*[1-9]|\b[1-9]\d*\s*\+\s*" + _LEGACY_ID + r"|"
        r"\[\s*" + _LEGACY_ID + r"\s*(?:[-+]\s*\d+\s*)?\]")),
    ("Legacy capacity measure outside the catalog", re.compile(
        r"\b(?:simConfigured_|simRoutable_|simAssembled_|simExternallyVisible_|simRadioStackSlots_)\b")),
    ("card count compared with a literal", re.compile(
        _CARD_COUNT_NAME + r"\s*" + _COMPARE + r"\s*[2-9]\d*\b|\b[2-9]\d*\s*" + _COMPARE + r"\s*[\w.>-]*?" +
        _CARD_COUNT_NAME + r"|\bsim(?:Held|InFlight|Units|Unresolved)_\s*" + _COMPARE + r"\s*[2-9]\d*\b|"
        r"\b[2-9]\d*\s*" + _COMPARE + r"\s*[\w.>-]*sim(?:Held|InFlight|Units|Unresolved)_|" +
        _CARD_COLLECTION + r"\s*" + _COMPARE + r"\s*[2-9]\d*\b")),
)
# Architecture-owned exceptions, each tied to one rule, one file and one token with its contract.
# Feature work never extends this table; a new need is an architecture change with review.
MULTI_CARD_APPROVED = {
    ("count-named constant", "infrastructure/compatibility/api/real_sim_count_query.cpp", "THREE_SLOT_COUNT"):
        "Approved Legacy caller-visibility adjustment of a raw three-slot real-SIM count",
    ("Legacy capacity measure outside the catalog", "infrastructure/assembly/slot_catalog.h", None):
        "Declares the independent host-authored Legacy capacity measures",
    ("Legacy capacity measure outside the catalog", "infrastructure/assembly/slot_catalog.cpp", "simConfigured_"):
        "Named Legacy single-slot mode predicate; slot legality uses catalog membership",
}


# Every one of these has a single definition; a second one would be a second owner of the same fact.
KEY_TYPES = ("SimRequestId", "SimStepRef", "SimDefaultRole", "SimAccountFieldRevisions", "SimSubscriptionId",
             "SimSlotId", "SimRuntimeOperationStore", "SimAccountRegistry", "SimAssignmentAggregate",
             "SimTopologyService", "SimAssignmentService", "SimCardRuntime", "SimSessionRegistry",
             "SimResourceBarrier", "SimLoadSession", "SimLocalCardRequests")


# What the compiler takes as one piece: a raw string, a number with its digit separators, a literal or a comment. A quote that
# is not closed ends with its line. check_library_use.py lets Clang confirm this reading for every file.
PIECES = re.compile(r'\b(?:u8|[uUL])?R"([^()\\\s]{0,16})\([\s\S]*?\)\1"|\b\d(?:[eEpP][+-]|\'?[\w.])*|'
                    r'(?:\b(?:u8|[uUL]))?"(?:\\.|[^"\\\n])*"?|\'(?:\\.|[^\'\\\n])*\'?|//[^\n]*|/\*[\s\S]*?(?:\*/|\Z)')
SPACE = r"(?:[^\S\n]|\0)*"  # Every kind of blank that the compiler skips inside a line, form feeds included.
DIRECTIVE = r"^" + SPACE + r"(?:#|%:)" + SPACE


def blanked(text, unwanted):
    """
    Blanks the unwanted pieces of a text, as the compiler puts a blank for a comment.

    A piece may span lines while the line that it stands in goes on behind it. Its line breaks move to the end of that line, so a
    directive stays in one piece and the lines that follow keep their numbers.
    """
    breaks = 0

    def replace(match):
        nonlocal breaks
        if match[0] == "\n":
            moved, breaks = breaks, 0
            return "\n" * (moved + 1)
        if not unwanted(match[0]):
            return match[0]
        breaks += match[0].count("\n")
        return " " * max(1, len(match[0]) - match[0].count("\n"))

    return re.sub(PIECES.pattern + r"|\n", replace, text) + "\n" * breaks


# The scans below depend on nothing but the text, and the self-tests check the same files many times.
@lru_cache(maxsize=None)
def code_with_line_breaks(text):
    """Blank comments while keeping line breaks and string literals, so findings keep their line numbers."""
    return blanked(text, lambda piece: piece.startswith(("//", "/*")))


@lru_cache(maxsize=None)
def logical_code(text):
    """
    Returns the code as the compiler reads its directives, with every line at its old number.

    C++ removes line splices before it recognizes words, comments and directives, so a scan that looks for one of them has to
    work on this text.
    """
    joined = re.sub(r"(?:[^\n]*\\[^\S\n]*\n)+[^\n]*", lambda m: re.sub(r"\\[^\S\n]*\n", "", m[0]) + "\n" * m[0].count("\n"),
                    text.removeprefix("\ufeff"))
    return code_with_line_breaks(joined)


def without_strings(code):
    """Blank string literals, so that a directive or a word inside one is not taken for code."""
    return blanked(code, lambda piece: re.match(r'(?:u8|[uUL])?R?"', piece))


@lru_cache(maxsize=None)
def includes_of(text):
    """Returns (line, operand) of every include."""
    code = logical_code(text)
    return [(code.count("\n", 0, match.start(1)) + 1, match[1])
            for match in re.finditer(DIRECTIVE + r"(?:include|import)(\w*[^\n]*)", code, re.M)]


@lru_cache(maxsize=None)
def multi_card_matches(text):
    """Returns (rule, token, line, matched text) of every multi-card rule in one file."""
    code = logical_code(text)
    return [(rule, re.search(r"\w+", match[0])[0], code.count("\n", 0, match.start()) + 1, match[0].strip())
            for rule, pattern in MULTI_CARD_RULES for match in pattern.finditer(code)]


@lru_cache(maxsize=None)
def key_type_definitions(text):
    """Counts the definitions of every key type in one file."""
    code = logical_code(text)
    return Counter({symbol: len(re.findall(r'\b(?:enum\s+class|class|struct)\s+' + symbol + r'\b[^;{]*\{', code))
                    for symbol in KEY_TYPES})


def check_multi_card_rules(files):
    """Reject fixed card, slot and capacity counts in Target production sources; see MULTI_CARD_RULES."""
    findings = []
    for name, path in sorted(files.items()):
        for rule, token, line, text in multi_card_matches(path.read_text()):
            if (rule, name, None) in MULTI_CARD_APPROVED or (rule, name, token) in MULTI_CARD_APPROVED:
                continue
            findings.append(f"{name}:{line}: {rule}: {text}")
    if findings:
        raise ValueError("Multi-card count/slot gate: " + "; ".join(findings))
    return len(files)


def category(name):
    """Return the target registered at the handoff for an existing file, or None for a later file."""
    for target, files in SOURCE_GROUPS.items():
        if name in files:
            return target
    return None


# Planned business subdirectories authorized by SIM_Migration_Tasks.json that held no files at handoff.
# Explicit entries preserve strict directory-to-target isolation without relaxing sibling or parent directories.
PLANNED_DIRECTORY_TARGETS = {
    "card/carrier/config": frozenset({"runtime_core"}),
    "card/carrier/matching": frozenset({"runtime_core"}),
    "card/phonebook": frozenset({"runtime_core"}),
    "card/sms_storage": frozenset({"runtime_core"}),
    "card/carrier/privilege": frozenset({"runtime_core"}),
}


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
        found |= set(PLANNED_DIRECTORY_TARGETS.get(directory, ()))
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
    return PIECES.sub(lambda m: "" if m[0].startswith(("//", "/*")) else m[0], text)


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
    definitions = Counter()
    library = []
    strange = [found for name, path in sorted(files.items()) for found in unreadable(name, path.read_bytes())]
    if strange:
        raise refusal(strange)
    for name, path in sorted(files.items()):
        text = path.read_text()
        definitions += key_type_definitions(text)
        graph[name] = set()
        for line, directive in includes_of(text):
            where = f"{name}:{line}"
            literal = re.fullmatch(r'\s*(["<])([^">]+)[">]\s*', directive)
            if not literal:
                raise ValueError(f"Unsupported non-literal include: {where}: {directive.strip()}. Name the header itself")
            delimiter, include = literal.groups()
            if delimiter == "<":
                found = include_finding(where, include)
                library += [found] if found else []
                continue
            candidates = [(path.parent / include).resolve(), (source / include).resolve()]
            resolved = next((p for p in candidates if p.is_file()), None)
            if resolved is None or not resolved.is_relative_to(source.resolve()):
                raise ValueError(f"Missing or out-of-scope quoted include: {where}: {include}. Production code includes only "
                                 "headers of services/multisim; reach platform code through a port of the Owner")
            provider = resolved.relative_to(source.resolve()).as_posix()
            if provider not in files or not allowed_edge(owner[name], owner[provider]):
                raise ValueError(f"Forbidden include: {where} -> {provider}. {owner[name]} may not depend on "
                                 f"{owner.get(provider)}; use a contract or types header of that Owner and let Assembly connect "
                                 "them (docs/MultiSIM_CPP_Coding_Standard.md#architecture)")
            user_target, provider_target = owner[name], owner[provider]
            if user_target != provider_target:
                if provider not in targets[provider_target]["public"]:
                    raise ValueError(f"Non-public GN header: {where} -> {provider}. Include a public header of {provider_target}")
                if not dependency_visible(user_target, provider_target):
                    raise ValueError(f"GN dependency missing for include: {where} -> {provider}. {user_target} does not list "
                                     f"{provider_target} in BUILD.gn")
            graph[name].add(provider)
    if library:
        raise refusal(library)
    reject_cycles(graph, "include")
    check_multi_card_rules(files)
    for symbol in KEY_TYPES:
        if definitions[symbol] != 1:
            raise ValueError(f"Expected one definition of {symbol}, found {definitions[symbol]}")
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
