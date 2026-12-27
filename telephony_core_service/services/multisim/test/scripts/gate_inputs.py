#!/usr/bin/env python3
"""
What each check of a delivery reads, so that an unchanged input is not checked twice.

AREAS names every kind of tracked file once and READS lists the areas that a check uses. A file that belongs to no area
counts for every check: a new kind of file never slips through. For the C++ checks the source files are narrowed down
further to those that Ninja and the Python processes really read in the run whose result is reused.

deliver.py records what the processes of every check read (read_record/sitecustomize.py). It does not reuse a result
whose check read a file outside this list, and stops when the list of the candidate itself misses one:
  gate_inputs.py --check target --reads DIRECTORY
"""
import argparse
import functools
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

import delivery_rules as rules
from _paths import REPO

TEST = rules.TEST
SCRIPTS = TEST + 'scripts/'
SOURCES = rules.SOURCE_SUFFIXES
# Component-relative patterns, first match wins. A directory ends with a slash.
AREAS = {
    'component readme': ('services/multisim/README.md',),
    'rule documents': tuple(sorted(name.removeprefix(rules.PREFIX) if name.startswith(rules.PREFIX) else '../' + name
                                   for name in rules.RULE_DOCUMENTS)),
    'frozen archive': (TEST + 'docs/archive/',),
    'flow catalog': (TEST + 'docs/test_flow_catalog.json', TEST + 'docs/Test_Flow_Traceability.md'),
    'ledger': ('docs/SIM_Migration_Tasks.json',),
    'evidence': (TEST + 'docs/evidence/',),
    'coverage registers': (TEST + 'docs/*.json',),
    'documents': ('docs/', TEST + 'docs/', TEST + '*README.md', 'services/multisim/*README.md', 'README*.md', '../README.md'),
    'baseline replay': (TEST + 'cases/architecture/handoff_baseline.json', TEST + 'cases/architecture/historical_baseline.py',
                        SCRIPTS + 'run_architecture.py', SCRIPTS + '_paths.py'),
    'architecture rules': (TEST + 'cases/architecture/',),
    'self-tests': (TEST + 'cases/internal/infrastructure/',),
    'check data': (TEST + 'cases/data/', TEST + 'config/*.json'),
    'upstream objects': (TEST + 'config/upstream_*.pack',),
    'delivery tools': tuple(SCRIPTS + name for name in (
        'deliver.py', 'delivery_times.py', 'gate_inputs.py', 'read_record/')),
    'record tools': tuple(SCRIPTS + name for name in (
        'check_document_references.py', 'check_upstream_sync.py', 'check_cpp_naming.py', 'check_test_naming.py',
        'check_test_integrity.py', 'check_public_api.py', 'check_device.py', 'compare_runs.py', 'technical.py')),
    'controlled defects': (SCRIPTS + 'mutations.py',),
    'behavior proofs': (SCRIPTS + 'behavior_guardrail.py',),
    'run tools': tuple(SCRIPTS + name for name in (
        'admission_policy.py', 'audit_replacement_execution.py', 'backend_selector.py', 'behavior_diagnosis.py',
        'behavior_evidence.py', 'behavior_trace.py', 'build_replacement.py', 'check_capabilities.py', 'check_editor.py',
        'check_shared_binary.py', 'ci_gate.py', 'compare_backends.py', 'debug.py', 'decision_governance.py', 'delivery_rules.py',
        'device.py', 'flow_lldb.py', 'generate_manager_seam.py', 'generate_ril_mock.py', 'handoff_inventory.py', 'host_build_contract.py',
        'prepare_dependencies.py', 'prepare_openssl.py', 'prepare_runtime.py', 'primary_results.py', 'profile_safety.py',
        'run_gtest.py', 'source_boundaries.py', 'target_sources.py', 'task_board.py', 'test.py', 'test_flow_catalog.py',
        'update_case_sources.py', 'verify_migration.py')) + (TEST + 'cases/internal/*.py',),
    'test project': (TEST + 'cases/', TEST + 'framework/', TEST + 'BUILD.gn', TEST + '.gitignore'),
    'target production': (rules.SIM, 'sim_target_sources.gni'),
    'component': ('BUILD.gn', 'bundle.json', 'telephony_core_service.gni', 'sim_legacy_sources.gni', 'services/', 'interfaces/',
                  'frameworks/', 'utils/', 'common/', 'telephonyres/', 'sa_profile/', 'libtel_core_service.versionscript'),
    'project settings': ('test/', '../.vscode/', '../.gitignore', '.gitignore'),
    'plain files': ('figures/', 'figures*', 'LICENSE', 'OAT.xml', 'Cargo.toml', 'hisysevent.yaml', '../.codegraph/', '.gitee/',
                    '../"telephony_core_service/figures/'),
}
RUN = ('run tools', 'check data', 'coverage registers', 'test project', 'target production', 'component')
READS = {
    # The replay runs on the bytes of one fixed commit, which the manifest names, and on the frozen evidence files.
    'baseline': ('baseline replay', 'architecture rules'),
    'architecture': ('component readme', 'baseline replay', 'architecture rules', 'run tools', 'check data', 'test project', 'target production',
                     'component'),
    'technical': tuple(name for name in AREAS if name not in ('plain files',)),
    'target': (*RUN, 'flow catalog', 'baseline replay', 'ledger'),
    'legacy': (*RUN, 'frozen archive', 'baseline replay', 'ledger'),
    'legacy_mutation': (*RUN, 'controlled defects', 'baseline replay', 'ledger'),
}
# Checks whose C++ inputs come from the build that produced the result.
BUILDS = {'target': ('sim_test_target_host', 'sim_test_target_shared_host', 'sim_test_replacement_target_host'),
          'legacy': ('sim_test_host', 'sim_component_test', 'sim_primary_slot_entry_test', 'sim_g2a_query_test',
                     'sim_upstream_query_test', 'sim_primary_slot_real_test', 'sim_bootstrap_characterization',
                     'sim_test_replacement_legacy_host', 'sim_capability_probe'),
          'legacy_mutation': ('sim_test_host',)}
OWN = (Path(__file__), Path(__file__).parent / 'read_record/sitecustomize.py')
TOOLS = (('clang++', '--version'), ('ld.gold', '--version'), ('gn', '--version'), ('ninja', '--version'),
         ('llvm-cov', '--version'), ('git', '--version'),
         # The compiler does not report system headers, so the versions of all installed packages stand for them.
         ('dpkg-query', '-W'))


@functools.lru_cache(maxsize=None)
def area(path):
    """Returns the area of a repository-relative file, or None for a file of an unknown kind."""
    name = path.removeprefix(rules.PREFIX) if path.startswith(rules.PREFIX) else '../' + path
    # The production areas are whole directories; a new file of the test project below them stays unknown.
    titles = [title for title in AREAS if not name.startswith(TEST) or title not in ('target production', 'component')]
    return next((title for title in titles if any(rules.covers(pattern, name) for pattern in AREAS[title])), None)


def counts(check, path):
    """Returns whether a tracked file can decide the result of a check. An unknown file counts for every check."""
    found = area(path)
    return found is None or found in READS[check]


@functools.lru_cache(maxsize=None)
def tool_versions():
    """Digests the versions of every tool and library that takes part in a build, a run or a replay."""
    lines = ['python ' + sys.version]
    for command in TOOLS:
        try:
            done = subprocess.run(command, capture_output=True, text=True)
            lines.append(command[0] + ' ' + (done.stdout or done.stderr).strip())
        except OSError:
            lines.append(command[0] + ' missing')
    return rules.digest('\n'.join(lines))


def split(check, lines):
    """Splits the ls-tree lines of a commit that count for a check into (all others, C++ sources of a build)."""
    fixed, sources = [], {}
    for line in lines:
        state, path = line.split('\t', 1)
        if not counts(check, path):
            continue
        if check in BUILDS and path.endswith(SOURCES):
            sources[path] = state.split()[2]
        else:
            fixed.append(line)
    return fixed, sources


def mark(check, command, lines):
    """Digests everything but the C++ sources: the files, the command, the tools, this list itself and the recorder."""
    fixed, _ = split(check, lines)
    return rules.digest('\n'.join([check, command, tool_versions(), *(rules.digest(path.read_bytes()) for path in OWN), *fixed]))


def recorded(directory, place):
    """Returns the repository-relative files that the Python processes of a check read in its working copy."""
    found, place = set(), Path(place).resolve()
    for path in Path(directory).glob('*.txt'):
        for name in path.read_text(encoding='utf-8', errors='surrogateescape').splitlines():
            if name.startswith(f'{place}/'):
                # An import may take the compiled form of a module; its source is the input.
                found.add(re.sub(r'__pycache__/([^/]+)\.cpython-\d+(?:\.opt-\d)?\.pyc$', r'\1.py', name.removeprefix(f'{place}/')))
    return found


def undeclared(check, reads, tracked):
    """Returns the tracked files that a check read although the list above says that it does not."""
    return sorted(name for name in reads if name in tracked and not counts(check, name))


def built_from(build, targets):
    """
    Returns every file outside the build directory that decides the given targets, or None when Ninja cannot tell.

    That is what the graph names, what the compiler reported for each object, the GN files and the linked libraries.
    """
    build = Path(build)
    ninja = lambda *words: subprocess.run(['ninja', '-C', str(build), *words], capture_output=True, text=True)
    inputs, known = ninja('-t', 'inputs', *targets), ninja('-t', 'deps')
    if inputs.returncode or known.returncode or not (build / 'build.ninja.d').is_file():
        return None
    names = [line for line in inputs.stdout.splitlines() if not line.startswith('ninja:')]
    headers, current = {}, None
    for line in known.stdout.splitlines():
        if line.startswith('    '):
            current.append(line.strip())
        elif line.strip() and not line.startswith('ninja:'):
            current = headers.setdefault(line.rpartition(': #deps')[0], []) if line.endswith('(VALID)') else []
    objects = [name for name in names if name.endswith('.o')]
    if not objects or any(name not in headers for name in objects):
        return None
    names += [name for item in objects for name in headers[item]]
    names += (build / 'build.ninja.d').read_text().replace('\\\n', ' ').partition(':')[2].split()
    names += [word for text in build.rglob('*.ninja') for line in re.findall(r'^\s*libs = (.*)$', text.read_text(), re.M)
              for word in line.split() if word.startswith('/')]
    files = {Path(build / name).resolve() for name in names if not name.endswith(('.o', '.stamp', '.a', '.so')) or name.startswith('/')}
    return {path for path in files if not path.is_relative_to(build.resolve()) and path.is_file()}


def sources_of(check, build, place, lines, reads):
    """
    Describes the C++ inputs of a finished build: {used: {file: content}, unused: [files], outside: {file: content}}.

    Returns None when they cannot be determined; then every source file counts.
    """
    files = built_from(build, BUILDS[check])
    if files is None:
        return None
    place, now = Path(place).resolve(), split(check, lines)[1]
    inside = {path.relative_to(place).as_posix() for path in files if path.is_relative_to(place)} | set(reads)
    if any(name.endswith(SOURCES) and name not in now for name in inside):
        return None
    return {'used': {name: now[name] for name in sorted(inside) if name in now},
            'unused': sorted(set(now) - inside),
            'outside': {str(path): file_digest(path) for path in sorted(files) if not path.is_relative_to(place)}}


def file_digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest() if Path(path).is_file() else None


def changed(manifest, sources):
    """Returns why the C++ sources of a commit are not those of a finished build; empty when the result still holds."""
    if manifest is None:
        return ['C++ 输入未知']
    known = set(manifest['used']) | set(manifest['unused'])
    return ([name for name, content in manifest['used'].items() if sources.get(name) != content]
            + [name for name in sources if name not in known]
            + [name for name in manifest['unused'] if name not in sources]
            + [name for name, content in manifest['outside'].items() if file_digest(name) != content])


def load(path):
    try:
        return json.loads(Path(path).read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return None


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--check', choices=sorted(READS), required=True)
    parser.add_argument('--reads', type=Path, required=True, help='Directory with the record of one run')
    args = parser.parse_args()
    listed = subprocess.run(['git', '-c', 'core.quotepath=off', 'ls-files'], cwd=REPO, capture_output=True, text=True, check=True)
    reads = recorded(args.reads, REPO)
    missing = undeclared(args.check, reads, set(listed.stdout.splitlines()))
    for name in missing:
        print(f'{name}: {args.check} 读取了它，但 gate_inputs.py 的 READS 没有列出它所属的 {area(name)}')
    print(f'inputs of {args.check}: {len(reads)} files read, {len(missing)} not listed')
    return 1 if missing else 0


if __name__ == '__main__':
    raise SystemExit(main())
