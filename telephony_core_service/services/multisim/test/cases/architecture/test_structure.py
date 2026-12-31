#!/usr/bin/env python3
"""Real include/GN mutations in a disposable copy exercise the boundary guard.

Historical replay negatives (source drift, documentation moves) run unchanged from the
handoff baseline snapshot; see historical_baseline.py.
"""

import sys as _sys
from pathlib import Path as _Path
_TEST_ROOT = next(p for p in _Path(__file__).resolve().parents if (p / "scripts/_paths.py").is_file())
_sys.path.insert(0, str(_TEST_ROOT / "scripts"))
from _paths import TEST as _TEST, CORE as _CORE, REPO as _REPO
_sys.path.insert(0, str(_TEST / "cases/architecture"))
from pathlib import Path
import re
import shutil
import sys
import tempfile
import json
import unittest
from unittest.mock import patch

sys.dont_write_bytecode = True
from check_structure import SOURCE, check, includes_of, logical_code
import historical_baseline


class BoundaryGuard(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="multisim-boundary-negative-")
        cls.source = Path(cls.temporary.name) / "core/services/multisim"
        shutil.copytree(SOURCE, cls.source, ignore=shutil.ignore_patterns("test", "tools"))

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def mutate(self, name, transform, expected):
        path = self.source / name
        before = path.read_text()
        try:
            path.write_text(transform(before))
            with self.assertRaisesRegex(ValueError, expected):
                check(self.source)
        finally:
            path.write_text(before)

    def test_forbidden_includes(self):
        cases = [
            ("infrastructure/compatibility/api/real_sim_count_query.h", "account/topology_service.h"),
            ("infrastructure/compatibility/api/real_sim_count_query.h", "card/runtime/card_runtime.h"),
            ("infrastructure/sim_identity.h", "account/topology_service.h"),
            ("account/account_registry.h", "infrastructure/request/request_context.h"),
            ("account/topology_service.h", "role_assignment/assignment_service.h"),
            ("card/runtime/card_runtime.h", "account/number/set_show_number_use_case.h"),
            ("card/runtime/card_runtime.h", "infrastructure/compatibility/api/legacy_boundary_ports.h"),
            ("infrastructure/compatibility/api/legacy_sim_facade.h", "account/topology_service.h"),
            ("account/topology_requests.h", "account/account_registry.h"),
        ]
        for source, included in cases:
            with self.subTest(source=source, included=included):
                self.mutate(source, lambda s: s + '\n#include "' + included + '"\n', "Forbidden include")

    def test_missing_include(self):
        self.mutate("infrastructure/sim_identity.h", lambda s: s + '\n#include "missing_header.h"\n',
                    "Missing or out-of-scope")

    def test_macro_and_continued_includes(self):
        self.mutate("infrastructure/sim_identity.h", lambda s: s +
                    '\n#define PRIVATE_HEADER "account/topology_service.h"\n#include PRIVATE_HEADER\n',
                    "Unsupported non-literal include")
        self.mutate("infrastructure/sim_identity.h", lambda s: s +
                    '\n#include \\\n "account/topology_service.h"\n', "Forbidden include")

    def test_include_cycle(self):
        self.mutate("infrastructure/sim_identity.h", lambda s: s + '\n#include "infrastructure/request/request_ref.h"\n',
                    "include cycle")

    def test_target_cycle(self):
        def add_dependency(text):
            return text.replace('source_set("assignment_contracts") {',
                                'source_set("assignment_contracts") {\n  deps = [ ":topology_contracts" ]', 1)
        self.mutate("BUILD.gn", add_dependency, "GN target cycle")

    def test_target_reverse_dependency(self):
        self.mutate("BUILD.gn", lambda s: s.replace('source_set("sim_values") {',
                    'source_set("sim_values") {\n  deps = [ ":runtime_core" ]', 1), "Forbidden GN dependency")

    def test_target_dynamic_list(self):
        self.mutate("BUILD.gn", lambda s: s.replace('source_set("sim_values") {',
                    'source_set("sim_values") {\n  deps += [ ":runtime_core" ]', 1), "Unsupported dynamic GN list")

    def test_target_not_reachable(self):
        self.mutate("BUILD.gn", lambda s: s.replace('    ":assembly_core",\n', ''),
                    "GN skeleton group must cover")

    def test_private_header_export(self):
        self.mutate("BUILD.gn", lambda s: s.replace('  public = [ "infrastructure/request/request_context.h" ]',
                    '  public = []'), "Non-public GN header")

    def test_duplicate_owner(self):
        self.mutate("infrastructure/sim_identity.h", lambda s: s + "\nstruct SimRequestId { int duplicate; };\n",
                    "Expected one definition of SimRequestId")

    def register(self, target, names, build):
        sources = '  sources = [\n' + ''.join(f'    "{name}",\n' for name in names)
        marker = f'source_set("{target}") {{'
        start = build.index(marker)
        index = build.index('  sources = [\n', start)
        return build[:index] + sources + build[index + len('  sources = [\n'):]

    def with_new_source(self, name, text, target, expected=None, build=None):
        path, gn = self.source / name, self.source / "BUILD.gn"
        before = gn.read_text()
        try:
            path.write_text(text)
            gn.write_text(build(before) if build else self.register(target, [name], before))
            if expected:
                with self.assertRaisesRegex(ValueError, expected):
                    check(self.source)
            else:
                self.assertGreater(check(self.source)["files"], 0)
        finally:
            path.unlink()
            gn.write_text(before)

    def test_new_source_takes_its_gn_target(self):
        # Ordinary Card and Assignment additions need only their GN registration.
        self.with_new_source("card/records/linear_ef_reader.h",
                             '#include "card/records/ef_records_runtime.h"\n', "runtime_core")
        self.with_new_source("role_assignment/role_choice.cpp",
                             '#include "role_assignment/assignment_service.h"\n', "assignment_cases")

    def test_new_source_keeps_target_edges(self):
        self.with_new_source("card/records/linear_ef_reader.h",
                             '#include "account/topology_service.h"\n', "runtime_core", "Forbidden include")
        self.with_new_source("role_assignment/role_choice.h",
                             '#include "role_assignment/assignment_service.h"\n', "assignment_domain",
                             "Forbidden include")

    def test_new_source_cannot_join_foreign_target(self):
        # A business source placed into Assembly or another Owner's target is rejected even
        # when every include it makes would be visible from that target.
        self.with_new_source("role_assignment/role_policy.cpp",
                             '#include "role_assignment/assignment_service.h"\n', "assembly_core",
                             "already owns its directory")
        self.with_new_source("card/records/linear_ef_reader.cpp", "namespace {}\n", "assignment_cases",
                             "already owns its directory")

    def test_new_directory_uses_nearest_registered_directory(self):
        # The probe directory must not collide with a directory a real change may already add.
        path = Path(tempfile.mkdtemp(prefix="boundary_probe_", dir=self.source / "card/records"))
        name = path.relative_to(self.source).as_posix() + "/probe.cpp"
        try:
            self.with_new_source(name, "namespace {}\n", "runtime_core")
            self.with_new_source(name, "namespace {}\n", "assembly_core", "already owns its directory")
        finally:
            path.rmdir()

    def test_planned_carrier_privilege_directory_targets(self):
        # Planned ARA-M privilege directory accepts runtime_core while rejecting foreign targets,
        # forbidden edges, and unregistered sibling/parent directories.
        privilege_dir = self.source / "card/carrier/privilege"
        created_privilege = not privilege_dir.exists()
        created_carrier = not (self.source / "card/carrier").exists()
        privilege_dir.mkdir(parents=True, exist_ok=True)
        try:
            self.with_new_source(
                "card/carrier/privilege/probe.cpp",
                '#include "card/esim/channel/euicc_channel.h"\n'
                '#include "card/runtime/card_command_transport.h"\n',
                "runtime_core",
            )
            self.with_new_source(
                "card/carrier/privilege/probe.cpp",
                "namespace {}\n",
                "assembly_core",
                "already owns its directory",
            )
            self.with_new_source(
                "card/carrier/privilege/probe.cpp",
                "namespace {}\n",
                "assignment_cases",
                "already owns its directory",
            )
            self.with_new_source(
                "card/carrier/privilege/probe.cpp",
                '#include "account/topology_service.h"\n',
                "runtime_core",
                "Forbidden include",
            )
            self.with_new_source(
                "card/carrier/unregistered_probe.cpp",
                "namespace {}\n",
                "runtime_core",
                "already owns its directory",
            )
        finally:
            if created_privilege and privilege_dir.exists():
                privilege_dir.rmdir()
            if created_carrier and (self.source / "card/carrier").exists():
                (self.source / "card/carrier").rmdir()

    def test_new_source_without_gn_target(self):
        path = self.source / "card/records/linear_ef_reader.cpp"
        try:
            path.write_text("namespace {}\n")
            with self.assertRaisesRegex(ValueError, "exactly one GN target"):
                check(self.source)
        finally:
            path.unlink()

    def test_registered_source_keeps_its_target(self):
        def move(build):
            build = build.replace('    "role_assignment/assignment_aggregate.cpp",\n', '', 1)
            return self.register("assembly_core", ["role_assignment/assignment_aggregate.cpp"], build)
        self.mutate("BUILD.gn", move, "GN source misclassified")

    def test_new_target_needs_architecture_rule(self):
        def add_target(build):
            return build.replace('source_set("sim_values") {', 'source_set("card_shortcut") {\n'
                                 '  testonly = true\n  check_includes = true\n}\n\nsource_set("sim_values") {', 1
                                 ).replace('    ":assembly_core",\n', '    ":assembly_core",\n    ":card_shortcut",\n', 1)
        self.mutate("BUILD.gn", add_target, "Unregistered GN target")

    def test_historical_evidence_is_frozen(self):
        manifest = historical_baseline.load_manifest()
        name = manifest["frozen_evidence"][0]
        repo = SOURCE.parents[2]
        original = (repo / name).read_bytes()
        reads = {name: original + b"\n"}
        with self.assertRaisesRegex(ValueError, "Historical evidence changed after the handoff baseline"):
            historical_baseline.verify_frozen_evidence(
                repo, manifest, lambda item: reads.get(item, (repo / item).read_bytes()))
        with self.assertRaisesRegex(ValueError, "Historical evidence changed after the handoff baseline"):
            historical_baseline.verify_frozen_evidence(
                repo, manifest, lambda item: None if item == name else (repo / item).read_bytes())
        self.assertEqual(historical_baseline.verify_frozen_evidence(repo, manifest), len(manifest["frozen_evidence"]))

    def test_historical_baseline_objects_are_fixed(self):
        manifest = historical_baseline.load_manifest()
        repo = SOURCE.parents[2]
        historical_baseline.verify_objects(repo, manifest)
        changed = dict(manifest, trees=dict(manifest["trees"]))
        changed["trees"]["telephony_core_service/services/multisim"] = "0" * 40
        with self.assertRaisesRegex(ValueError, "Handoff baseline tree differs"):
            historical_baseline.verify_objects(repo, changed)
        with self.assertRaisesRegex(ValueError, "Handoff baseline commit is not available"):
            historical_baseline.verify_objects(repo, dict(manifest, commit="f" * 40))

    def test_historical_manifest_cannot_be_narrowed(self):
        manifest = historical_baseline.load_manifest()
        repo = SOURCE.parents[2]
        narrowed = dict(manifest, frozen_evidence=[name for name in manifest["frozen_evidence"]
                                                   if not name.endswith("af2_m1_source_evolution.json")])
        with self.assertRaisesRegex(ValueError, "Frozen evidence list omits baseline records"):
            historical_baseline.verify_objects(repo, narrowed)
        path = SOURCE / "test/cases/architecture/handoff_baseline.json"
        for replay in ([], manifest["replay"][:2]):
            with tempfile.TemporaryDirectory() as directory:
                copy = Path(directory) / path.name
                copy.write_text(json.dumps(dict(manifest, replay=replay)))
                with self.assertRaisesRegex(ValueError, "replay must run the fixed baseline guards"):
                    historical_baseline.load_manifest(copy)

    def test_retired_top_level_directory(self):
        for name in ("common", "support", "integration", "startup", "compatibility", "card_selection"):
            path = self.source / name
            path.mkdir()
            try:
                with self.subTest(directory=name):
                    with self.assertRaisesRegex(ValueError, "Unsupported top-level directory"):
                        check(self.source)
            finally:
                path.rmdir()

    def test_unlisted_source(self):
        path = self.source / "card/records/forgotten.h"
        try:
            path.write_text("struct Forgotten {};\n")
            with self.assertRaisesRegex(ValueError, "exactly one GN target"):
                check(self.source)
        finally:
            path.unlink()

    def test_multi_card_count_and_slot_gate(self):
        # Each addition injects one fixed card, slot or capacity count into real production code.
        cases = [
            ("account/topology_service.cpp", "constexpr int32_t kFallback = SIM_SLOT_COUNT;"),
            ("device/resource/activation_capacity_admission.cpp", "constexpr uint32_t MAX_ACTIVE_SIM_COUNT = 3;"),
            ("infrastructure/compatibility/api/legacy_primary_entry.cpp",
             "bool IsThirdSlot(SimSlotId slot) { return slot.simLegacySlotId_ == 2; }"),
            ("role_assignment/assignment_service.cpp", "const SimSlotId kVirtualSlot {2};"),
            ("infrastructure/assembly/sim_module_factory.cpp",
             "SimSubscriptionId Dense(SimSlotId slot) { return {slot.simLegacySlotId_ + 1}; }"),
            ("infrastructure/compatibility/api/legacy_primary_entry.cpp",
             "uint32_t Bound(const SimSlotCatalog &catalog) { return catalog.Capacities().simConfigured_.value_or(0); }"),
            ("device/resource/resource_barrier.cpp",
             "bool Full(const SimCapacityUsage &usage) { return usage.simHeld_ + usage.simInFlight_ >= 3; }"),
            ("account/binding_index.cpp",
             "bool TooMany(const std::vector<SimSlotDescriptor> &slots) { return slots.size() > 4; }"),
            ("account/topology_service.cpp",
             "bool Limited(uint32_t activeSubscriptionCount) { return activeSubscriptionCount >= 4; }"),
            ("account/topology_service.cpp", "bool Full(uint32_t maxActive) { return maxActive == 4; }"),
            ("account/topology_service.cpp", "bool Over() const { return ActiveSimCount() > 2; }"),
            ("account/binding_index.cpp",
             "int Dense(const std::vector<int> &cards, SimSlotId slot) { return cards[slot.simLegacySlotId_]; }"),
            ("role_assignment/assignment_service.cpp",
             "bool Pair(const std::map<SimSlotId, int> &simRolesBySlot_) { return simRolesBySlot_.size() == 2; }"),
            # The approved Legacy visibility constant is bound to its own file, not to a name or directory.
            ("infrastructure/assembly/slot_catalog.cpp", "constexpr int32_t THREE_SLOT_COUNT = 3;"),
        ]
        for name, addition in cases:
            with self.subTest(source=name, addition=addition):
                self.mutate(name, lambda s: s + "\n" + addition + "\n", "Multi-card count/slot gate")

    def test_multi_card_gate_ignores_comments_and_unrelated_numbers(self):
        path = self.source / "account/topology_service.cpp"
        before = path.read_text()
        try:
            path.write_text(before + "\n// SIM_SLOT_COUNT and slot == 2 in a comment are not code.\n"
                            "constexpr uint32_t RETRY_BUDGET = 3;\n"
                            "bool Retry(uint32_t simAttemptCount) { return simAttemptCount < 5; }\n"
                            "bool Port(int32_t simPortIndex) { return simPortIndex == 2; }\n"
                            "bool Eid(const std::string &simEuiccEid_) { return simEuiccEid_.size() != 32; }\n"
                            "bool Name(const std::string &profileNickname) { return profileNickname.size() > 64; }\n"
                            "int Pending(std::map<SimSlotId, int> &simPendingBySlot_, SimSlotId slot)"
                            " { return simPendingBySlot_[slot]; }\n"
                            "int ById(std::map<int32_t, int> &byId, int32_t simId) { return byId[simId]; }\n"
                            "bool Again(uint32_t slotRetryCount) { return slotRetryCount >= 3; }\n"
                            "bool Retry(uint32_t simMaxRetries_) { return simMaxRetries_ >= 3; }\n"
                            "bool Apdu(int32_t simApduPortNumber_) { return simApduPortNumber_ > 2; }\n")
            self.assertGreater(check(self.source)["files"], 0)
        finally:
            path.write_text(before)

    def test_comment_does_not_add_dependency(self):
        path = self.source / "infrastructure/sim_identity.h"
        before = path.read_text()
        try:
            path.write_text(before + '\n/*\n#include "account/topology_service.h"\n*/\n')
            self.assertGreater(check(self.source)["files"], 0)
        finally:
            path.write_text(before)

    def test_standard_headers_need_no_registration(self):
        name = "card/runtime/card_runtime.cpp"
        path, headers = self.source / name, ("algorithm", "chrono", "deque", "numeric", "queue", "random", "shared_mutex", "stack",
                                             "unordered_map", "unordered_set", "stdint.h")
        before = path.read_text()
        try:
            path.write_text("".join(f"#include <{header}>\n" for header in headers) + "// #include <pthread.h>\n" + before)
            check(self.source)
        finally:
            path.write_text(before)

    def test_platform_and_unknown_headers_state_place_and_rule(self):
        name = "card/runtime/card_runtime.cpp"
        for header, rule in (("pthread.h", "LIB-PLATFORM"), ("unistd.h", "LIB-PLATFORM"), ("sys/epoll.h", "LIB-PLATFORM"),
                             ("ffrt.h", "LIB-PLATFORM"), ("event_handler.h", "LIB-PLATFORM"), ("vendor/tool.hpp", "LIB-PLATFORM"),
                             ("future", "LIB-ASYNC"), ("filesystem", "LIB-FILE"), ("semaphore", "LIB-VERSION")):
            with self.subTest(header=header):
                self.mutate(name, lambda s: f"\n\n#include <{header}>\n" + s,
                            rf"\[{rule}\] {re.escape(name)}:3：<{re.escape(header)}>")
        # Spellings that hide the directive from a simple search.
        for text in ("#include \\\n  <pthread.h>\n", "  #  include/* */<pthread.h>\n", "#inc\\\nlude <pthread.h>\n",
                     "%:include <pthread.h>\n", "\f#include <pthread.h>\n", "#\v\finclude <pthread.h>\n",
                     "\ufeff#include <pthread.h>\n", "#inc\\  \nlude <pthread.h>\n",
                     "const char *raw = R\"(/*)\";\n#include <pthread.h>\n", "int n = 1'0; int c = '/*';\n#include <pthread.h>\n"):
            with self.subTest(text=text):
                self.mutate(name, lambda s: text + s, "LIB-PLATFORM")

    def test_unusual_blanks_do_not_hide_a_dependency(self):
        for text in ("\f#include", "#\finclude", "\v#\vinclude", "\ufeff#include"):
            with self.subTest(text=text):
                self.mutate("card/runtime/card_runtime.cpp", lambda s: text + ' "role_assignment/assignment_service.h"\n' + s,
                            "Forbidden include")

    def test_open_quote_hides_nothing(self):
        for quote in ("don't", '"'):
            for text, expected in (('#include "role_assignment/assignment_service.h"', "Forbidden include"),
                                   ("#include <sys/socket.h>", "LIB-PLATFORM"),
                                   ("static constexpr int MAX_SIM_COUNT = 2;", "Multi-card count/slot gate"),
                                   ("namespace Q { class SimSlotId { int x; }; }", "Expected one definition of SimSlotId")):
                with self.subTest(quote=quote, text=text):
                    self.mutate("card/runtime/card_runtime.cpp", lambda s: f"#define SIM_A {quote} /*\n{text}\n#define SIM_B {quote} */\n" + s,
                                expected)

    def test_comment_and_blank_inside_a_directive_hide_nothing(self):
        for start in ("# /* note\n */ include", "#include /* note\n\n */", "/* note\n */ # /* one\n */ /* two\n */ include"):
            for header, expected in (('"role_assignment/assignment_service.h"', "Forbidden include"),
                                     ('"infrastructure/assembly/sim_module.h"', "Forbidden include"),
                                     ("<sys/socket.h>", "LIB-PLATFORM")):
                with self.subTest(start=start, header=header):
                    self.mutate("card/runtime/card_runtime.cpp", lambda s: f"{start} {header}\n" + s, expected)
        self.mutate("card/runtime/card_runtime.cpp", lambda s: '\u180e#include "role_assignment/assignment_service.h"\n' + s,
                    "LIB-TEXT.*card_runtime.cpp:1：字符 U\\+180E")

    def test_line_numbers_behind_a_comment_that_spans_lines(self):
        text = '# /* one\n two */ include <vector> /* three\n */\n#include "a.h"\nauto raw = R"(\n)"; /*\n*/ int a;\n#include "b.h"\n'
        self.assertEqual([(1, " <vector>"), (4, ' "a.h"'), (8, ' "b.h"')],
                         [(line, operand.rstrip()) for line, operand in includes_of(text)])
        self.assertEqual(text.count("\n"), logical_code(text).count("\n"))

    def test_all_header_findings_are_listed_at_once(self):
        self.mutate("card/runtime/card_runtime.cpp", lambda s: "#include <pthread.h>\n#include <future>\n" + s,
                    r"(?s)LIB-PLATFORM.*:1：.*LIB-ASYNC.*:2：")

    def test_include_errors_state_the_line(self):
        for include, expected in (("role_assignment/assignment_service.h", r"Forbidden include: account/topology_service.h:2 -> "),
                                  ("card/records/missing.h", r"Missing or out-of-scope quoted include: account/topology_service.h:2: ")):
            with self.subTest(include=include):
                self.mutate("account/topology_service.h", lambda s: f'\n#include "{include}"\n' + s, expected)


if __name__ == "__main__":
    unittest.main()
