#!/usr/bin/env python3
"""Exercise the approved comment-only source-evolution layer."""

import sys as _sys
from pathlib import Path as _Path
_TEST_ROOT = next(p for p in _Path(__file__).resolve().parents if (p / "scripts/_paths.py").is_file())
_sys.path.insert(0, str(_TEST_ROOT / "scripts"))
from _paths import CORE as _CORE, REPO as _REPO
_sys.path.insert(0, str(_TEST_ROOT / "cases/architecture"))

import copy
import hashlib
from pathlib import Path
import tempfile
import unittest

from comment_evolution import (
    load_manifest,
    modified_cpp_paths,
    parse_cpp_status_rows,
    require_cpp_equivalent,
    validate_manifest,
    verify_current_source,
)
from source_evolution import load_manifest as load_evolution_manifest, migration_inputs, p1_1_t01_t3_targets


SOURCE = _CORE / "services/multisim"
ARCHITECTURE = _TEST_ROOT / "cases/architecture"


class CppEffectiveTokenGuard(unittest.TestCase):
    def assert_changed(self, before, after):
        with self.assertRaisesRegex(ValueError, "C\\+\\+ effective tokens changed"):
            require_cpp_equivalent(before, after, "mutation.cpp")

    def test_comment_only_changes_preserve_effective_tokens(self):
        before = (
            b'#include "port.h"\n'
            b'int32_t Read(const char *text) {\n'
            b'    return text ? 7 : -1;\n'
            b'}\n'
        )
        after = (
            b'#include "port.h"\n'
            b'/** @brief Reads the original code. */\n'
            b'int32_t Read(const char *text) {\n'
            b'    // Preserve the legacy fallback value.\n'
            b'    return text ? 7 : -1;\n'
            b'}\n'
        )
        require_cpp_equivalent(before, after, "approved.cpp")

    def test_identifier_condition_and_return_changes_are_rejected(self):
        before = b"int32_t Read(int32_t value) { if (value) { return 7; } return -1; }\n"
        for after in (
            b"int32_t Read(int32_t renamed) { if (renamed) { return 7; } return -1; }\n",
            b"int32_t Read(int32_t value) { if (value > 0) { return 7; } return -1; }\n",
            b"int32_t Read(int32_t value) { if (value) { return 8; } return -1; }\n",
        ):
            with self.subTest(after=after):
                self.assert_changed(before, after)

    def test_constants_string_character_and_raw_literals_are_rejected(self):
        before = (
            b'int Read() { auto text = "old"; auto raw = R"(old)"; '
            b"auto marker = 'a'; return 0x10; }\n"
        )
        for after in (
            before.replace(b'"old"', b'"new"'),
            before.replace(b"R\"(old)\"", b"R\"(new)\""),
            before.replace(b"'a'", b"'b'"),
            before.replace(b"0x10", b"0x11"),
        ):
            with self.subTest(after=after):
                self.assert_changed(before, after)

    def test_struct_member_changes_are_rejected(self):
        self.assert_changed(
            b"struct Receipt { int simResult_; };\n",
            b"struct Receipt { int simOutcome_; };\n",
        )

    def test_macro_and_preprocessor_changes_are_rejected(self):
        before = b"#define READ_VALUE(value) ((value) + 1)\n#if READ_VALUE(1)\nint value;\n#endif\n"
        for after in (
            before.replace(b"READ_VALUE", b"WRITE_VALUE"),
            before.replace(b"+ 1", b"+ 2"),
            before.replace(b"#if READ_VALUE(1)", b"#if 0"),
            before.replace(b"#endif", b"#else\nint other;\n#endif"),
        ):
            with self.subTest(after=after):
                self.assert_changed(before, after)

    def test_macro_function_spacing_is_preprocessor_significant(self):
        self.assert_changed(
            b"#define F(value) ((value) + 1)\n",
            b"#define F/**/(value) ((value) + 1)\n",
        )

    def test_line_sensitive_macro_is_rejected_after_line_shift(self):
        self.assert_changed(
            b"int value = __LINE__;\n",
            b"// A newline changes the __LINE__ result.\nint value = __LINE__;\n",
        )

    def test_line_splices_are_lexed_before_comments(self):
        require_cpp_equivalent(
            b"#define VALUE 1\\\n + 2\nint value = VALUE;\n",
            b"#define VALUE 1\\\n + 2 /* unit is unchanged */\nint value = VALUE;\n",
            "splice.cpp",
        )


class CommentEvolutionManifestGuard(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.manifest = load_manifest(ARCHITECTURE)

    def test_positive_manifest_and_active_source_match(self):
        before, after = validate_manifest(_REPO, self.manifest)
        self.assertEqual(len(before), 161)
        self.assertEqual(len(after), 161)
        version = load_evolution_manifest('p1_1_t01_t3_20261207')
        verify_current_source(SOURCE, self.manifest, set(version['files']) | set(version.get('test_files', {})))
        for name, expected in version['files'].items():
            self.assertEqual(hashlib.sha256((SOURCE / name).read_bytes()).hexdigest(), expected)
        for name, expected in version.get('test_files', {}).items():
            self.assertEqual(hashlib.sha256((SOURCE / name).read_bytes()).hexdigest(), expected)

    def test_predecessor_replay_reaches_historical_frozen_sources(self):
        inputs = migration_inputs(SOURCE, _REPO)
        self.assertIn("account/activation/activation_progress.cpp", inputs)

    def test_tampered_file_hash_is_rejected(self):
        manifest = copy.deepcopy(self.manifest)
        first = next(iter(manifest["files"]))
        manifest["files"][first] = "0" * 64
        with self.assertRaisesRegex(ValueError, "approved digest differs"):
            validate_manifest(_REPO, manifest)

    def test_tampered_token_evidence_is_rejected(self):
        manifest = copy.deepcopy(self.manifest)
        first = next(iter(manifest["token_fingerprints"]))
        manifest["token_fingerprints"][first] = "0" * 64
        with self.assertRaisesRegex(ValueError, "token evidence differs"):
            validate_manifest(_REPO, manifest)

    def test_wrong_predecessor_commit_is_rejected(self):
        manifest = copy.deepcopy(self.manifest)
        manifest["baseline"] = "51b5294122798d22a14a91b3a7f7ac66b551126d" + "^"
        with self.assertRaisesRegex(ValueError, "approved predecessor"):
            validate_manifest(_REPO, manifest)

    def test_unregistered_exemption_is_rejected(self):
        manifest = copy.deepcopy(self.manifest)
        unregistered = "infrastructure/assembly/exports/sim_module_export.h"
        manifest["files"][unregistered] = "0" * 64
        manifest["predecessor_files"][unregistered] = "0" * 64
        manifest["token_fingerprints"][unregistered] = "0" * 64
        with self.assertRaisesRegex(ValueError, "exactly match the committed C\\+\\+ diff"):
            validate_manifest(_REPO, manifest)

    def test_deleted_cpp_path_is_rejected(self):
        baseline = self.manifest["baseline"]
        commit = self.manifest["commit"]
        self.assertEqual(len(modified_cpp_paths(_REPO, baseline, commit)), 161)
        with self.assertRaisesRegex(ValueError, "non-modification status"):
            parse_cpp_status_rows([
                "D\ttelephony_core_service/services/multisim/account/removed.cpp",
            ])

    def test_unapproved_later_comment_version_is_rejected(self):
        name = "account/activation/activation_progress.cpp"
        approved = (SOURCE / name).read_bytes()
        with tempfile.TemporaryDirectory(prefix="multisim-comment-negative-") as directory:
            root = Path(directory)
            target = root / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(approved + b"\n// Unapproved later version.\n")
            manifest = {"files": {name: hashlib.sha256(approved).hexdigest()}}
            with self.assertRaisesRegex(ValueError, "source input differs"):
                verify_current_source(root, manifest)

    def test_exact_approved_current_comment_version_is_accepted(self):
        name = "account/activation/activation_progress.cpp"
        approved = (SOURCE / name).read_bytes()
        with tempfile.TemporaryDirectory(prefix="multisim-comment-positive-") as directory:
            root = Path(directory)
            target = root / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(approved)
            verify_current_source(root, {"files": {name: hashlib.sha256(approved).hexdigest()}})


if __name__ == "__main__":
    unittest.main()
