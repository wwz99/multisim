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
import shutil
import sys
import tempfile
import json
import unittest
from unittest.mock import patch

sys.dont_write_bytecode = True
from check_structure import SOURCE, check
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

    def test_comment_does_not_add_dependency(self):
        path = self.source / "infrastructure/sim_identity.h"
        before = path.read_text()
        try:
            path.write_text(before + '\n/*\n#include "account/topology_service.h"\n*/\n')
            self.assertGreater(check(self.source)["files"], 0)
        finally:
            path.write_text(before)


if __name__ == "__main__":
    unittest.main()
