#!/usr/bin/env python3
"""Prepare one Host GN graph and build the requested Ninja targets."""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shlex
import subprocess
import sys
import tempfile
from time import perf_counter

from host_build_contract import check_host_build
from target_sources import check_target_sources

TEST = Path(__file__).resolve().parents[1]
REPO = TEST.parents[3]
HOST_ROOT = TEST / 'framework/internal/host'
LEGACY = ['sim_test_host', 'sim_component_test', 'sim_primary_slot_entry_test',
          'sim_g2a_query_test', 'sim_upstream_query_test', 'sim_primary_slot_real_test',
          'sim_bootstrap_characterization', 'sim_test_replacement_legacy_host']
REAL = LEGACY[-3:]
SHARED_TEST = 'sim_test_target_shared_host'
SHARED_ELF = 'libtel_sim_service_host.so'
REPLACEMENT_TEST = 'sim_test_replacement_target_host'
TARGET = ['sim_test_target_host', SHARED_TEST, REPLACEMENT_TEST]
PROBE = 'sim_capability_probe'
CMI_BENCHMARK = 'sim_core_manager_inner_benchmark'
def read_json(path, default):
    try:
        return json.loads(path.read_text())
    except (FileNotFoundError, ValueError):
        return default


def write_json(path, data):
    return write_if_changed(path, json.dumps(data, indent=2) + '\n')


def write_if_changed(path, content):
    if path.is_file() and path.read_text() == content:
        return False
    with tempfile.NamedTemporaryFile(mode='w', dir=path.parent, delete=False) as stream:
        stream.write(content)
    Path(stream.name).replace(path)
    return True


def cpp_sources(root):
    return sorted(path.relative_to(root).as_posix() for path in root.rglob('*.cpp'))


def file_identity(path):
    info = path.stat()
    return [info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns]


def cache_key(paths):
    digest = hashlib.sha256()
    for path in sorted(paths):
        digest.update(os.fsencode(path) + b'\0' + repr(file_identity(path)).encode() + b'\0')
    return digest.hexdigest()


def verify_group(name, files, verify, previous, current, timing, full):
    start = perf_counter()
    files = list(files)
    key = cache_key(files)
    reused = not full and previous.get(name) == key
    if not reused:
        verify()
        if key != cache_key(files):
            raise ValueError(f'{name} files changed during verification')
    current[name] = key
    timing[name] = {'seconds': perf_counter() - start, 'reused': reused, 'files': len(files)}


def digest_file(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check_hashes(root, hashes):
    for name, expected in hashes.items():
        if digest_file(root / name) != expected:
            raise ValueError('Pinned dependency differs: ' + str(root / name))


def verify_dependencies(output, values, targets, full, timing):
    lock_path = HOST_ROOT / 'configs/dependency_lock.json'
    lock_bytes = lock_path.read_bytes()
    lock = json.loads(lock_bytes)
    cache = output / 'dependency-verification.json'
    old = read_json(cache, {})
    context = {'version': 1, 'lock_sha256': hashlib.sha256(lock_bytes).hexdigest(), 'config': values}
    previous = old.get('groups', {}) if isinstance(old, dict) and old.get('context') == context else {}
    if not isinstance(previous, dict):
        previous = {}
    current = dict(previous)
    root = Path(values['gtest_root'])
    if not root.is_dir():
        raise FileNotFoundError('Pinned GoogleTest source directory is missing: ' + str(root))
    start = perf_counter()
    files = sorted(path for path in root.rglob('*') if path.is_file())
    timing['googletest_inventory'] = perf_counter() - start

    def verify_gtest():
        digest = hashlib.sha256()
        for path in files:
            digest.update(os.fsencode(path.relative_to(root)) + b'\0' + path.read_bytes() + b'\0')
        if digest.hexdigest() != lock['googletest']['tree_sha256']:
            raise ValueError('GoogleTest source differs from dependency_lock.json')

    verify_group('googletest', files, verify_gtest, previous, current, timing, full)
    headers = {row['path']: row['sha256'] for row in lock['platform_headers']}
    verify_group('platform_headers', (HOST_ROOT / name for name in headers),
                 lambda: check_hashes(HOST_ROOT, headers), previous, current, timing, full)
    if set(targets).intersection(REAL):
        if not values['openssl_root'] or not values['sim028_runtime_root']:
            raise FileNotFoundError('Real Primary requires prepared --openssl-root and --runtime-root')
        openssl = Path(values['openssl_root'])
        metadata = openssl / 'sim_dependency.json'
        start = perf_counter()
        if json.loads(metadata.read_text()) != lock['openssl_headers']:
            raise ValueError('Real Primary requires pinned --openssl-root prepared by prepare_openssl.py')
        headers = lock['openssl_headers']['header_sha256']
        # Include new header files in the inventory. Unlisted headers may shadow pinned declarations.
        installed = {str(path.relative_to(openssl)) for folder in {Path(name).parent for name in headers}
                     for path in (openssl / folder).rglob('*.h') if path.is_file()}
        if installed != set(headers):
            raise ValueError('OpenSSL pinned header inventory differs from dependency_lock.json')
        verify_group('openssl', [metadata, *(openssl / name for name in headers)],
                     lambda: check_hashes(openssl, headers), previous, current, timing, full)
        timing['openssl']['seconds'] = perf_counter() - start
        runtime = Path(values['sim028_runtime_root'])
        metadata = runtime / 'runtime_dependencies.json'
        start = perf_counter()
        archives = json.loads(metadata.read_text())['archives']
        required = {'libsim028_strings.a', 'libsim028_securec.a', 'libsim028_cjson.a'}
        if set(archives) != required or {path.name for path in runtime.glob('*.a')} != required:
            raise ValueError('Native Runtime archive inventory differs from the Host link inputs')
        verify_group('native_runtime', [metadata, *(runtime / name for name in archives)],
                     lambda: check_hashes(runtime, archives), previous, current, timing, full)
        timing['native_runtime']['seconds'] = perf_counter() - start
    write_json(cache, {'context': context, 'groups': current})


def graph_reason(build, values, previous):
    required = ('args.gn', 'build.ninja', 'build.ninja.stamp', 'build.ninja.d',
                'toolchain.ninja', 'compile_commands.json')
    if not all((build / name).is_file() for name in required):
        return 'missing_graph_input_or_output'
    if values != previous:
        return 'configuration_changed'
    assignment = r'\s*(\w+)\s*=\s*("(?:[^"\\]|\\.)*"|true|false)\s*'
    actual_args = (build / 'args.gn').read_text()
    assignments = re.findall(assignment, actual_args)
    if re.sub(assignment, '', actual_args).strip() or len(assignments) != len(values) or (
            {key: json.loads(value) for key, value in assignments} != values):
        return 'gn_arguments_changed'
    # GN emits make-style paths in this depfile. Compare with the same stamp
    # Ninja uses for automatic regeneration, including imported GN/GNI inputs.
    depfile = (build / 'build.ninja.d').read_text()
    stamp = (build / 'build.ninja.stamp').stat().st_mtime_ns
    inputs = shlex.split(depfile.replace('\\\n', ' '))[1:]
    if not inputs:
        return 'missing_graph_inputs'
    for name in inputs:
        path = build / name
        if not path.is_file() or path.stat().st_mtime_ns > stamp:
            return 'changed_graph_input:' + name
    return None


def update_clangd_database(database, destination):
    start = perf_counter()
    identity_path = destination.with_suffix(destination.suffix + '.identity.json')
    identity = {
        'database': file_identity(database),
        'generator': file_identity(Path(__file__).resolve()),
        'schema': 1,
    }
    cached = read_json(identity_path, {})
    if destination.is_file() and cached.get('input_identity') == identity:
        return {
            'seconds': perf_counter() - start,
            'changed': False,
            'commands': cached.get('commands', 0),
            'excluded_reference_sources': cached.get('excluded_reference_sources', 0),
            'reused': True,
        }
    rows = json.loads(database.read_text())
    excluded = []
    retained = []
    for row in rows:
        source = (Path(row['directory']) / row['file']).resolve()
        if '/test/framework/internal/host/g2a_reference/' in source.as_posix():
            excluded.append(source.as_posix())
        else:
            retained.append(row)
    destination.parent.mkdir(parents=True, exist_ok=True)
    changed = write_json(destination, retained)
    write_json(identity_path, {
        'input_identity': identity,
        'commands': len(retained),
        'excluded_reference_sources': len(excluded),
    })
    return {
        'seconds': perf_counter() - start,
        'changed': changed,
        'commands': len(retained),
        'excluded_reference_sources': len(excluded),
        'reused': False,
    }


def exact_case(pattern):
    return re.fullmatch(r'[\w/]+\.[\w/]+', pattern) is not None


def case_source_inventory(cases=TEST / 'cases'):
    return {
        'members': cpp_sources(cases),
        'classifiers': {
            str(path.relative_to(cases)): file_identity(path)
            for path in sorted(cases.glob('*.cpp'))
        },
        'schema': 2,
    }


def update_case_manifest(output, incremental, trace):
    source_list = TEST / 'cases/sources.gni'
    cache_path = output / 'case-source-inventory.json'
    script = TEST / 'scripts/update_case_sources.py'
    source_before = file_identity(source_list) if source_list.exists() else None
    start = perf_counter()
    inventory = {'script': file_identity(script),
                 'sources': case_source_inventory(),
                 'manifest': source_before}
    previous = read_json(cache_path, {}) if incremental else {}
    reused = previous == inventory
    if not reused:
        subprocess.run([sys.executable, '-B', str(script)], check=True)
        source_after = file_identity(source_list) if source_list.exists() else None
        inventory['manifest'] = source_after
        write_json(cache_path, inventory)
    trace['source_manifest'] = {
        'seconds': perf_counter() - start,
        'changed': not reused and source_before != inventory['manifest'],
        'inventory_reused': reused,
        'case_sources': len(inventory['sources']),
    }


def literal_cases(pattern):
    parts = pattern.split(':')
    return parts if all(map(exact_case, parts)) else []


def route_cases(database, groups):
    """Use current GN source membership and literal GoogleTest registrations as routing hints."""
    targets = {target for group in groups for target in group['targets']}
    by_source = {}
    registration = re.compile(
        r'\b(?:TEST|TEST_F|TEST_P|TYPED_TEST|TYPED_TEST_P)\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)')
    for row in json.loads(database.read_text()):
        path = Path(os.path.abspath(Path(row['directory']) / row['file']))
        if not path.is_relative_to(TEST / 'cases'):
            continue
        # The Host GN CXX tool names objects <target>.<source>.o.
        match = re.search(r' -o\s+(.+)$', row['command'])
        if match:
            target = Path(shlex.split(match[1])[0]).name.split('.', 1)[0]
            if target in targets:
                by_source.setdefault(path, set()).add(target)
    registrations = {}
    for path, linked_targets in by_source.items():
        source = re.sub(r'/\*.*?\*/|//[^\n]*', '', path.read_text(), flags=re.S)
        for name in registration.findall(source):
            registrations.setdefault(name, set()).update(linked_targets)
    selected = []
    for group in groups:
        matches = []
        for pattern in literal_cases(group['filter']):
            suite, name = pattern.split('.', 1)
            # Ordinary, value-parameterized, and typed suite names.
            candidates = set().union(*(registrations.get((fixture, name.split('/')[0]), ())
                                       for fixture in suite.split('/')))
            matches.append(candidates.intersection(group['targets']))
        if matches and all(matches):
            selected.extend(target for target in group['targets'] if any(target in row for row in matches))
        else:
            selected.extend(group.get('fallback', group['targets']))
    return list(dict.fromkeys(selected))


def ninja_log(build_dir):
    """Returns {output: (start, end) in milliseconds} of the last run of every step."""
    path = build_dir / '.ninja_log'
    rows = (line.split('\t') for line in path.read_text().splitlines()[1:]) if path.is_file() else ()
    return {row[3]: (int(row[0]), int(row[1]), row[2]) for row in rows if len(row) >= 5}


def stage_seconds(before, after):
    """Splits one build into compiling and linking: the time during which at least one such step ran."""
    spans = {'compile': [], 'link': []}
    for name, row in after.items():
        if before.get(name) != row:
            stage = 'compile' if name.endswith('.o') else 'link' if '/' not in name and not name.endswith(('.ninja', '.a')) else None
            if stage:
                spans[stage].append(row[:2])
    stages = {}
    for stage, rows in spans.items():
        busy, reached = 0, 0
        for start, end in sorted(rows):
            busy, reached = busy + max(0, end - max(start, reached)), max(reached, end)
        stages[stage] = {'seconds': round(busy / 1000, 1), 'steps': len(rows),
                         'longest_step_seconds': round(max((end - start for start, end in rows), default=0) / 1000, 1)}
    return stages


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, default=REPO / '.host-out')
    parser.add_argument('--gtest-root', type=Path, default=os.environ.get('SIM_GTEST_ROOT'))
    parser.add_argument('--jobs', type=int, default=3)
    parser.add_argument(
        '--target', nargs='+', default=['sim_test_host'],
        choices=LEGACY + TARGET + [PROBE, CMI_BENCHMARK])
    parser.add_argument('--openssl-root', type=Path)
    parser.add_argument('--runtime-root', type=Path)
    parser.add_argument('--dependency-config', type=Path,
                        help='Explicit seed for a new output using prepared pinned dependencies')
    parser.add_argument('--debug-build', action='store_true')
    parser.add_argument('--sanitizer', choices=['asan', 'tsan'])
    parser.add_argument('--lto', action='store_true', help='Link with full LTO in a separate output')
    parser.add_argument('--incremental', action='store_true', help='Reuse verified dependency identities')
    parser.add_argument('--route', type=json.loads, help=argparse.SUPPRESS)
    parser.add_argument('--result', type=Path, help=argparse.SUPPRESS)
    args = parser.parse_args()
    if platform.system() != 'Linux' or platform.machine() != 'x86_64' or args.jobs < 1:
        parser.error('Requires Linux x86_64 and a positive --jobs value')
    if platform.libc_ver()[0] != 'glibc':
        parser.error('Host profile preinit protection currently requires the verified glibc ABI')
    output = args.out.resolve()
    if output == REPO or output in REPO.parents or output == TEST or TEST in output.parents:
        parser.error('Choose a dedicated build directory outside the test source')
    if args.debug_build + bool(args.sanitizer) + args.lto > 1:
        parser.error('Choose one of the Debug, sanitizer and full LTO profiles')
    if args.sanitizer and set(args.target) - set(TARGET):
        parser.error('Sanitizer profiles support the Target Host test executables')
    if args.debug_build or args.sanitizer or args.lto:
        output /= args.sanitizer or ('lto' if args.lto else 'debug')
    output.mkdir(parents=True, exist_ok=True)
    trace = {'requested_targets': args.target, 'dependencies': {}}
    with (output / '.build.lock').open('a') as build_lock:
        start = perf_counter()
        fcntl.flock(build_lock.fileno(), fcntl.LOCK_EX)
        entered = perf_counter()
        trace['lock_wait_seconds'] = entered - start
        try:
            build(args, output, trace)
        except (OSError, ValueError, subprocess.CalledProcessError) as error:
            trace['error'] = str(error)
            print('Host build failed: ' + str(error), file=sys.stderr)
            return 2 if isinstance(error, FileNotFoundError) else 1
        finally:
            trace['lock_hold_seconds'] = perf_counter() - entered
            if args.result:
                write_json(args.result, trace)
            print('Host build timings: ' + json.dumps(trace), flush=True)
    return 0


def build(args, output, trace):
    config = output / 'replacement.json'
    previous = read_json(config, {})
    if not isinstance(previous, dict):
        previous = {}
    roots = dict(previous)
    if (args.debug_build or args.sanitizer or args.lto) and not previous:
        inherited = read_json(output.parent / 'replacement.json', {})
        if isinstance(inherited, dict):
            roots = inherited
    if not roots and args.dependency_config:
        inherited = read_json(args.dependency_config, {})
        if not isinstance(inherited, dict):
            raise ValueError('Dependency seed must be a JSON object')
        roots = inherited
    root = args.gtest_root or roots.get('gtest_root')
    if not root:
        raise FileNotFoundError('Set SIM_GTEST_ROOT or --gtest-root to the pinned GoogleTest source')
    values = {'gtest_root': str(Path(root).resolve()),
              'production_root': str(REPO / 'telephony_core_service'),
              'host_debug': True,
              'openssl_root': str(args.openssl_root.resolve()) if args.openssl_root else roots.get('openssl_root', ''),
              'sim028_runtime_root': str(args.runtime_root.resolve()) if args.runtime_root else roots.get('sim028_runtime_root', '')}
    if args.debug_build:
        values['host_step_debug'] = True
    if args.lto:
        values['host_lto'] = True
    if args.sanitizer:
        values['host_' + args.sanitizer] = True
        runtime = subprocess.check_output(
            ['clang++', '-print-file-name=libclang_rt.' + args.sanitizer + '-x86_64.so'], text=True).strip()
        if not Path(runtime).is_absolute() or not Path(runtime).is_file():
            raise FileNotFoundError('Clang shared ' + args.sanitizer + ' runtime is missing')
        values['host_sanitizer_runtime_dir'] = str(Path(runtime).parent)
    build_dir = output / 'build'
    database = build_dir / 'compile_commands.json'
    update_case_manifest(output, args.incremental, trace)
    if set(args.target).intersection(TARGET):
        start = perf_counter()
        sources = check_target_sources()
        trace['target_source_manifest'] = {
            'seconds': perf_counter() - start, 'production_sources': len(sources), 'status': 'PASS',
        }
    reason = graph_reason(build_dir, values, previous)
    before = file_identity(database) if database.exists() else None
    start = perf_counter()
    database_seconds = None
    if reason:
        gnargs = ' '.join(key + '=' + json.dumps(value) for key, value in values.items())
        generated = subprocess.run(['gn', 'gen', str(build_dir), '--root=' + str(HOST_ROOT),
                                    '--export-compile-commands', '--args=' + gnargs],
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        print(generated.stdout, end='', flush=True)
        match = re.search(r'Generating compile_commands took (\d+)ms', generated.stdout)
        if match:
            database_seconds = int(match[1]) / 1000
        generated.check_returncode()
    trace['gn'] = {'seconds_including_compile_database': perf_counter() - start,
                   'count': int(bool(reason)), 'reason': reason}
    trace['compile_database_changed'] = before != file_identity(database)
    trace['compile_database_seconds'] = database_seconds
    trace['clangd_database'] = update_clangd_database(database, output / 'clangd/compile_commands.json')
    start = perf_counter()
    targets = route_cases(database, args.route) if args.route else args.target
    if not targets or not set(targets).issubset(args.target):
        raise ValueError('Target routing must select a nonempty subset of the requested targets')
    trace['targets'] = targets
    trace['route_seconds'] = perf_counter() - start
    verify_dependencies(output, values, targets, not args.incremental, trace['dependencies'])
    trace['configuration_changed'] = write_json(config, values)
    start = perf_counter()
    counts = {'CXX': 0, 'LINK': 0, 'SOLINK': 0, 'AR': 0, 'Regenerating': 0}
    env = dict(os.environ, NINJA_STATUS='[%f/%t] ')
    steps = ninja_log(build_dir)
    with subprocess.Popen(['ninja', '-C', str(build_dir), '-j', str(args.jobs), *targets],
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env) as child:
        for line in child.stdout:
            print(line, end='', flush=True)
            action = re.match(r'^\[\d+/\d+\] (\w+)', line)
            if action:
                name = 'AR' if action[1] == 'ar' else action[1]
                if name in counts:
                    counts[name] += 1
        code = child.wait()
    trace['ninja'] = {'seconds': perf_counter() - start, 'count': 1, 'actions': counts,
                      'stages': stage_seconds(steps, ninja_log(build_dir))}
    if code:
        raise ValueError(f'Ninja exited with status {code}')
    if not args.incremental or reason:
        check_host_build(build_dir, HOST_ROOT)
        trace['archive_ownership'] = 'PASS'
    artifacts = [*targets, SHARED_ELF] if {SHARED_TEST, REPLACEMENT_TEST}.intersection(targets) else targets
    trace['binary_identities'] = {name: file_identity(build_dir / name) for name in artifacts}


if __name__ == '__main__':
    raise SystemExit(main())
