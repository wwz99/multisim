#!/usr/bin/env python3
"""Check production archive ownership against the generated Host GN graph."""
import json
from pathlib import Path
import re
import shlex
import subprocess

from _paths import CORE, TEST
from source_boundaries import gn_tokens, literal_lists
from target_sources import TARGET_LOGICAL_ONLY, check_target_sources

LEGACY_ARCHIVE = '//:sim_legacy_production_host'
TARGET_ARCHIVE = '//:sim_target_production_host'
TARGET_TEST = '//:sim_test_target_host'
SHARED_LIBRARY = '//:sim_target_shared_host'
SHARED_TEST = '//:sim_test_target_shared_host'
REPLACEMENT_LEGACY = '//:sim_test_replacement_legacy_host'
REPLACEMENT_TARGET = '//:sim_test_replacement_target_host'
REPLACEMENT_CMI = '//:replacement_cmi'
# Only Legacy programs may end at an absent product function; a Target program must not refer to one at all.
ABSENT_FUNCTIONS = 'absent_product_functions.cpp'
LANGUAGE_FLAGS = ('exceptions', 'rtti')
CMI_HOST_ONLY_TOKENS = (
    'SimManagerPublicationRegistry',
    'PublishSimManagerForHost',
    'CloseSimManagerPublicationForHost',
    'WaitForSimManagerPublicationClose',
    'WaitForSimManagerPublicationDrain',
    'RevokeSimManagerPublicationForHost',
    'ClearHostRilForHost',
)


def cpp_under(paths, root):
    sources = set()
    for filename in paths:
        path = Path(filename)
        if path.suffix == '.cpp' and path.is_relative_to(root):
            sources.add(path.relative_to(root).as_posix())
    return sources


def require_exact(name, actual, expected):
    if actual != expected:
        raise ValueError(f'{name}: missing {sorted(expected - actual)}, unexpected {sorted(actual - expected)}')


def check_cmi_product_boundary(source, header):
    for path in (source, header):
        text = path.read_text()
        for token in CMI_HOST_ONLY_TOKENS:
            if token in text:
                raise ValueError(f'Host-only CMI lifecycle token entered production path: {token}')


def dependency_closure(graph, label):
    visited = set()
    pending = list(graph[label]['deps'])
    while pending:
        dep = pending.pop()
        if dep not in visited:
            visited.add(dep)
            pending.extend(graph[dep]['deps'])
    return visited


def legacy_host_sources():
    tokens = gn_tokens((CORE / 'sim_legacy_sources.gni').read_text())
    sources = set()
    for group in ('sim_legacy_core_sources', 'sim_legacy_esim_sources'):
        paths = literal_lists(tokens, group)
        if not paths:
            raise ValueError(f'Missing Legacy Host source group: {group}')
        for path in paths:
            match = re.fullmatch(r'\$sim_legacy_root/services/sim/src/([^/]+\.cpp)', path)
            if not match or match[1] in sources:
                raise ValueError(f'{group}: duplicate or foreign source: {path}')
            sources.add(match[1])
    return sources


def check_graph(graph, legacy_sources, target_sources, logical_sources, target_cases):
    target_root = CORE / 'services/multisim'
    old_root = CORE / 'services/sim/src'
    for label, root, expected in (
        (LEGACY_ARCHIVE, old_root, legacy_sources), (TARGET_ARCHIVE, target_root, target_sources)
    ):
        row = graph[label]
        if row['type'] != 'static_library' or row['testonly']:
            raise ValueError(f'{label} must be a reusable production archive')
        paths = row['sources']
        actual = cpp_under(paths, root)
        require_exact(label, actual, expected)
        if len(actual) != len(paths):
            raise ValueError(f'{label} has duplicate or foreign sources')
        for owner in dependency_closure(graph, label):
            if graph[owner]['testonly'] or any(Path(path).is_relative_to(TEST) for path in graph[owner].get('sources', [])):
                raise ValueError(f'{label} depends on a test target: {owner}')

    require_exact('Target logical-only CPP disposition', logical_sources - target_sources, set(TARGET_LOGICAL_ONLY))
    if not target_sources <= logical_sources:
        raise ValueError('Target Host archive includes CPP without logical GN ownership')
    shared_cases = {case for case in target_cases if case.startswith('cases/target/shared/')}
    replacement_cases = {case for case in target_cases if case.startswith('cases/target/replacement/')}
    require_exact('Target case source discovery', cpp_under(graph[TARGET_TEST]['sources'], TEST),
                  target_cases - shared_cases - replacement_cases)
    shared = graph[SHARED_LIBRARY]
    if shared['type'] != 'shared_library' or shared['testonly'] or shared['deps']:
        raise ValueError('Host SIM shared library must be independent production code')
    shared_sources = cpp_under(shared['sources'], target_root)
    require_exact('Host SIM shared library sources', shared_sources, target_sources)
    if len(shared['sources']) != len(shared_sources):
        raise ValueError('Host SIM shared library has duplicate or foreign sources')
    require_exact('Shared Target case source discovery', cpp_under(graph[SHARED_TEST]['sources'], TEST), shared_cases)
    shared_closure = dependency_closure(graph, SHARED_TEST)
    if shared_closure != {SHARED_LIBRARY, '//:test_entry', '//:googlemock', '//:googletest'}:
        raise ValueError('Shared test dependency closure contains an unapproved target')
    cmi = str(CORE / 'frameworks/native/src/core_manager_inner.cpp')
    require_exact('Replacement CMI source', set(graph[REPLACEMENT_CMI]['sources']), {cmi})
    for label in (REPLACEMENT_LEGACY, REPLACEMENT_TARGET):
        closure = dependency_closure(graph, label)
        require_exact(label + ' CMI owner', {dep for dep in closure | {label} if any(
            Path(source).name == 'core_manager_inner.cpp' for source in graph[dep].get('sources', []))},
            {REPLACEMENT_CMI})
        require_exact(label + ' CMI scenario', {case for case in cpp_under(graph[label]['sources'], TEST)
            if case.startswith('cases/target/replacement/')}, replacement_cases)
    require_exact('Target replacement dependency closure', dependency_closure(graph, REPLACEMENT_TARGET),
                  {SHARED_LIBRARY, REPLACEMENT_CMI, '//:replacement_core_consumer',
                   '//:scheduler_boundaries',
                   '//:test_entry', '//:googlemock', '//:googletest'})
    require_exact('Target replacement executable sources', set(graph[REPLACEMENT_TARGET]['sources']),
                  {str(TEST / case) for case in replacement_cases} |
                  {str(TEST / 'cases/internal/replacement/core_manager_inner_host_lifecycle.cpp'),
                   str(TEST / 'cases/internal/replacement/sim_replacement_host_lifecycle.cpp'),
                   str(TEST / 'cases/internal/replacement/target_ims_replacement_host.cpp'),
                   '//primary/security_boundary.cpp'})
    for label, row in graph.items():
        if row['type'] != 'executable':
            continue
        closure = dependency_closure(graph, label)
        linked = {Path(source).name for dep in closure | {label} for source in graph[dep].get('sources', [])}
        if ABSENT_FUNCTIONS in linked and (label == TARGET_TEST or {TARGET_ARCHIVE, SHARED_LIBRARY} & closure):
            raise ValueError(f'Target program links stand-ins for product functions that the Host lacks: {label}')
        if label == TARGET_TEST:
            if TARGET_ARCHIVE not in closure or any(
                cpp_under(graph[dep].get('sources', []), old_root) for dep in closure | {label}
            ):
                raise ValueError('Target test must link Target production and no Legacy SIM implementation')
        elif TARGET_ARCHIVE in closure:
            raise ValueError(f'Legacy or infrastructure executable links Target production: {label}')

    for label in ('//:sim_primary_slot_real_test', '//:sim_bootstrap_characterization', REPLACEMENT_LEGACY):
        closure = dependency_closure(graph, label)
        if LEGACY_ARCHIVE not in closure or '//:sim_production_host' in closure:
            raise ValueError(f'{label} must link only the full Legacy SIM archive')

    # GN emits defines before cflags. A later -U would silently select the unsupported implementation.
    macro = 'CORE_SERVICE_SUPPORT_ESIM'
    # These sibling source sets include conditional Legacy declarations in the same executable.
    header_users = {'//:primary_slot_entry_production', '//:bootstrap_launcher'}
    for label, row in graph.items():
        if label == LEGACY_ARCHIVE or LEGACY_ARCHIVE in row['deps'] or label in header_users:
            flags = row.get('cflags', []) + row.get('cflags_cc', [])
            undefined = '-U' + macro in flags or ('-U', macro) in zip(flags, flags[1:])
            if macro not in row.get('defines', []) or undefined:
                raise ValueError(f'{label} must compile with {macro}')
        elif macro in row.get('defines', []):
            raise ValueError(f'{label} must not inherit the Legacy eSIM feature')


def target_compile_effect(command):
    flags = {name: None for name in LANGUAGE_FLAGS}
    for argument in shlex.split(command):
        for name in LANGUAGE_FLAGS:
            if argument == f'-fno-{name}':
                flags[name] = False
            elif argument == f'-f{name}':
                flags[name] = True
    return flags


def check_target_compile_flags(database, production_root, expected_sources):
    rows = json.loads(database.read_text())
    commands = {}
    test_rows = 0
    for row in rows:
        source = (Path(row['directory']) / row['file']).resolve()
        if source.is_relative_to(production_root.resolve()):
            relative = source.relative_to(production_root.resolve())
            if relative.parts and relative.parts[0] == 'test':
                test_rows += 1
                continue
            commands.setdefault(relative.as_posix(), []).append(target_compile_effect(row['command']))
        elif str(source).startswith(str(TEST.resolve())):
            test_rows += 1
    missing = set(expected_sources) - set(commands)
    if missing:
        raise ValueError('Target Host production sources missing from compile database: ' + ', '.join(sorted(missing)))
    for source, effects in sorted(commands.items()):
        for effect in effects:
            for name, enabled in effect.items():
                if enabled is not False:
                    raise ValueError(
                        f'Target production compile flag is not finally disabled: {source}: {name}')
    return {'production_sources': len(commands), 'compile_units': sum(map(len, commands.values())),
            'test_sources': test_rows}


def check_host_build(build_dir, host_root):
    check_cmi_product_boundary(
        CORE / 'frameworks/native/src/core_manager_inner.cpp',
        CORE / 'interfaces/innerkits/include/core_manager_inner.h')
    graph = json.loads(subprocess.check_output(
        ['gn', 'desc', str(build_dir), '*', '--root=' + str(host_root), '--format=json'], text=True))
    target_sources = set(check_target_sources())
    logical = (CORE / 'services/multisim/BUILD.gn').read_text()
    check_graph(
        graph,
        legacy_host_sources(),
        target_sources,
        set(re.findall(r'"([^"\n]+\.cpp)"', logical)),
        {path.relative_to(TEST).as_posix() for path in (TEST / 'cases/target').rglob('*.cpp')},
    )
    check_target_compile_flags(
        build_dir / 'compile_commands.json', CORE / 'services/multisim', target_sources)


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path, help='Generated Host GN output directory')
    args = parser.parse_args()
    check_host_build(args.build.resolve(), TEST / 'framework/internal/host')
    print('Host production archive ownership and Target language flags: PASS')
