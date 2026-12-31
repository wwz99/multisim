#!/usr/bin/env python3
"""Check skeleton boundaries and run pure rules; optionally compile every unit with GN."""

import sys as _sys
from pathlib import Path as _Path
_TEST_ROOT = next(p for p in _Path(__file__).resolve().parents if (p / "scripts/_paths.py").is_file())
_sys.path.insert(0, str(_TEST_ROOT / "scripts"))
from _paths import TEST as _TEST, CORE as _CORE, REPO as _REPO
_sys.path.insert(0, str(_TEST / "cases/architecture"))
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from time import perf_counter

sys.dont_write_bytecode = True
from check_structure import SUFFIXES, check, check_migration, module_files
from check_open_closed_contracts import check as check_external_declarations
from check_language_compliance import check_language_compliance
from check_library_use import Analyzer, check_library_use


# The seconds of every part, kept beside the results so that a slow part is visible.
TIMES = {}
CLOCK = [perf_counter()]


def lap(part):
    """Books the time since the previous call on one part of the check."""
    now = perf_counter()
    TIMES[part] = round(TIMES.get(part, 0) + now - CLOCK[0], 1)
    CLOCK[0] = now


def frozen_baseline():
    """Verifies the fixed commit and the frozen evidence files without replaying the closed history."""
    from historical_baseline import load_manifest, verify_frozen_evidence, verify_objects
    manifest = load_manifest()
    verify_objects(_REPO, manifest)
    print(f"historical evidence: PASS ({verify_frozen_evidence(_REPO, manifest)} frozen files at "
          f"{manifest['commit'][:12]}; the replay is a check of its own)", flush=True)


def write_times(output):
    if output:
        output.mkdir(parents=True, exist_ok=True)
        (output / 'times.json').write_text(json.dumps(TIMES, indent=2) + '\n')
    print('times: ' + json.dumps(TIMES), flush=True)


def side_by_side(commands):
    """Runs independent compiler commands on every processor and fails when one of them fails."""
    with ThreadPoolExecutor(os.cpu_count() or 1) as pool:
        for done in list(pool.map(lambda command: subprocess.run(command, capture_output=True, text=True), commands)):
            sys.stderr.write(done.stderr)
            done.check_returncode()


def negative_controls(tests):
    """Runs the self-tests of the rules side by side; every one has to pass."""
    names = ("test_structure.py", "test_language_compliance.py", "test_library_use.py")
    with ThreadPoolExecutor(len(names)) as pool:
        runs = list(pool.map(lambda name: subprocess.run([sys.executable, "-B", str(tests / name)], stdout=subprocess.PIPE,
                                                         stderr=subprocess.STDOUT, text=True), names))
    for name, done in zip(names, runs):
        print(f"{name}:\n{done.stdout}", flush=True)
    for done in runs:
        done.check_returncode()


def library_use(compiler, source):
    """Lets the compiler report every use of a restricted library capability."""
    files = {path.relative_to(source).as_posix(): path for path in module_files(source) if path.suffix in SUFFIXES}
    with tempfile.TemporaryDirectory(prefix="multisim-library-use-") as temporary:
        result = check_library_use(source, files, Analyzer(compiler, temporary))
    print("library use: PASS " + json.dumps(result, sort_keys=True), flush=True)


def syntax_check(compiler, source, output):
    units = sorted(p for p in module_files(source) if p.suffix in (".h", ".cpp"))
    flags = [compiler, "-std=c++17", "-fno-exceptions", "-fno-rtti",
             "-Wall", "-Wextra", "-Werror", "-I", str(source)]
    side_by_side([flags + ["-x", "c++", "-fsyntax-only", str(unit)] for unit in units])
    combined = output / "all_headers.cpp"
    combined.write_text("".join('#include "' + p.relative_to(source).as_posix() + '"\n'
                                for p in units if p.suffix == ".h"))
    subprocess.run(flags + ["-fsyntax-only", str(combined)], check=True)
    print(f"syntax: PASS ({len(units)} independent units and one combined header TU)", flush=True)


def gn_build(compiler, source, output):
    component = source.parents[1]
    dotfile = (_TEST / 'cases/architecture') / "gn/.gn"
    build = output / "gn"
    subprocess.run(["gn", "gen", str(build), "--root=" + str(component),
                    "--dotfile=" + str(dotfile), "--check",
                    "--args=multisim_cxx=" + json.dumps(shutil.which(compiler) or compiler)], check=True)
    subprocess.run(["ninja", "-C", str(build), "-j", "4"], check=True)
    print("GN: PASS (all skeleton objects; no production link or startup)", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default="clang++")
    parser.add_argument("--check-syntax", action="store_true", help="Check each header/source independently")
    parser.add_argument("--with-gn", action="store_true", help="Also check headers and build all GN objects")
    parser.add_argument("--migration", action="store_true",
                        help="Verify the source-evolution history closed at the handoff baseline")
    parser.add_argument("--frozen", action="store_true",
                        help="Verify the baseline commit and the frozen evidence files; leave the replay to --replay-only")
    parser.add_argument("--replay-only", action="store_true",
                        help="Only verify and replay the closed history; its result depends on nothing but the baseline")
    parser.add_argument("--output", type=Path, help="Keep results in this directory outside the repository")
    args = parser.parse_args()
    tests = (_TEST / 'cases/architecture')
    source = _CORE / "services/multisim"
    if args.replay_only:
        check_migration(args.output / "historical-replay" if args.output else None)
        lap('replay')
        return write_times(args.output)
    print("structure: PASS " + json.dumps(check(source), sort_keys=True), flush=True)
    print("language: PASS " + json.dumps(check_language_compliance(source), sort_keys=True), flush=True)
    lap('structure and language')
    if args.frozen:
        frozen_baseline()
        lap('frozen evidence')
    if args.migration:
        # The baseline's own replay, structure and comment-evolution guards run on its committed bytes.
        check_migration(args.output / "historical-replay" if args.output else None)
        lap('replay')
    library_use(args.compiler, source)
    lap('library use')
    negative_controls(tests)
    lap('negative controls')
    check_external_declarations(args.compiler)
    lap('external declarations')
    suites = {
        "topology": ["infrastructure/assembly/slot_catalog.cpp", "account/binding_index.cpp",
                     "account/account_registry.cpp",
                     "account/discovery/discovery_observation_ledger.cpp",
                     "account/activation/activation_progress.cpp"],
        "resource": ["device/resource/resource_barrier.cpp"],
        "assignment": ["role_assignment/assignment_aggregate.cpp",
                       "role_assignment/primary/primary_switch_plan.cpp",
                       "card/esim/local_card_requests.cpp"],
        "runtime_protocol": ["card/state/session_registry.cpp", "card/records/load_session.cpp"],
    }
    with tempfile.TemporaryDirectory(prefix="multisim-architecture-rules-") as temporary:
        output = (args.output or Path(temporary)).resolve()
        if output.is_relative_to(source.parents[2]):
            parser.error("--output must be outside the repository")
        output.mkdir(parents=True, exist_ok=True)
        if args.check_syntax or args.with_gn:
            syntax_check(args.compiler, source, output)
            lap('syntax')
        for name, sources in suites.items():
            binary = Path(output) / name
            command = [args.compiler, "-std=c++17", "-fno-exceptions", "-fno-rtti",
                       "-Wall", "-Wextra", "-Werror",
                       "-UNDEBUG", "-I", str(source), str(tests / (name + "_rules.cpp"))]
            command.extend(str(source / item) for item in sources)
            subprocess.run(command + ["-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)
            print(name + ": PASS (pure rules only)", flush=True)
        lap('pure rules')
        if args.with_gn:
            gn_build(args.compiler, source, output)
            lap('GN build')
    write_times(args.output)


if __name__ == "__main__":
    main()
