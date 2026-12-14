#!/usr/bin/env python3
"""Verify the SIM Host shared-library graph, link inputs, exports and dependency providers."""

import argparse
import json
import os
from pathlib import Path
import re
import shlex
import subprocess

from _paths import CORE, TEST
from host_build_contract import check_host_build, require_exact, target_compile_effect
from source_boundaries import gn_tokens, literal_lists, target_body
from target_sources import SOURCE, TARGET_LOGICAL_ONLY, check_target_sources

HOST_ROOT = TEST / 'framework/internal/host'
LIBRARY = 'libtel_sim_service_host.so'
CONSUMER = 'sim_test_target_shared_host'
REPLACEMENT_CONSUMER = 'sim_test_replacement_target_host'
LEGACY_REPLACEMENT_CONSUMER = 'sim_test_replacement_legacy_host'
FACTORY = ('_ZN4OHOS9Telephony8MultiSim22CreateSimServiceModule'
           'ENS1_18SimCoreModulePortsENS1_25SimServiceAssignmentPortsENS1_17SimServiceStartupE')
VERSION = 'SIM_SERVICE_PRIVATE'
RUNTIMES = {
    'libstdc++.so.6', 'libgcc_s.so.1', 'libm.so.6', 'libc.so.6', 'libdl.so.2',
    'libpthread.so.0', 'librt.so.1', 'ld-linux-x86-64.so.2',
    'libclang_rt.asan-x86_64.so', 'libclang_rt.tsan-x86_64.so',
}
WEAK_CRT = {'_ITM_registerTMCloneTable', '_ITM_deregisterTMCloneTable', '__gmon_start__'}
HOST_IMPLEMENTATIONS = re.compile(
    r'TelRilManager|CoreManagerInner|TelephonyExtWrapper|CoreServiceHiSysEvent|'
    r'ImsCoreServiceClient|SatelliteServiceClient|RadioProtocolController|'
    r'OHOS::Telephony::(?:SimManager|EsimManager|MultiSimController)::|testing::|'
    r'FakeBlackBox|RecordingBlackBox'
)
ROLE_CMI_METHODS = tuple(
    f'OHOS::Telephony::CoreManagerInner::{method}'
    for role in ('CellularData', 'Voice', 'Sms')
    for method in (f'SetDefault{role}SlotId(int)', f'GetDefault{role}SlotId()', f'GetDefault{role}SimId(int&)')
)


def output(*command, **kwargs):
    return subprocess.check_output(command, text=True, **kwargs)


def check_cmi_symbols(symbol_table, expected):
    names = [line.split(' ', 2)[-1] for line in symbol_table.splitlines()]
    for name in expected:
        if names.count(name) != 1:
            raise ValueError(f'Replacement ELF must define exactly one {name}')


def verify_product_target(sources, declaration=None):
    path = SOURCE / 'infrastructure/assembly/exports/BUILD.gn'
    tokens = gn_tokens(path.read_text() if declaration is None else declaration)
    body = target_body(tokens, ('ohos_shared_library', 'tel_sim_service'))
    alternate_inputs = {'deps', 'external_deps', 'public_deps', 'public_external_deps', 'data_deps',
                        'libs', 'lib_dirs',
                        'configs', 'remove_configs', 'public_configs', 'all_dependent_configs',
                        'cflags', 'asmflags', 'defines', 'complete_static_lib', 'use_exceptions', 'use_rtti'}
    if set(body) & alternate_inputs:
        raise ValueError('Unexpected product SIM production dependency')
    expected = {
        'sources': 'sim_target_core_sources',
        'testonly': 'false',
        'install_enable': 'false',
        'version_script': '"libtel_sim_service.versionscript"',
        'branch_protector_ret': '"pac_ret"',
        'part_name': '"core_service"',
        'subsystem_name': '"telephony"',
        'cfi': 'true',
        'cfi_cross_dso': 'true',
    }
    for field, value in expected.items():
        positions = [i for i, token in enumerate(body) if token == field]
        if len(positions) != 1 or body[positions[0] + 1:positions[0] + 3] != ['=', value]:
            raise ValueError(f'Product SIM GN target must set {field} = {value}')
    if (body.count('cflags_cc') != 1 or
            literal_lists(body, 'cflags_cc') != ['-fno-exceptions', '-fno-rtti', '-fvisibility=hidden']):
        raise ValueError('Unexpected product SIM compiler options')
    if body.count('ldflags') != 1 or literal_lists(body, 'ldflags') != ['-Wl,-z,defs']:
        raise ValueError('Unexpected product SIM linker options')
    if tokens.count('"../../../../../sim_target_sources.gni"') != 1 or not sources:
        raise ValueError('Missing common product source manifest')
    return {'label_path': str(path.parent.relative_to(CORE)), 'admitted_sources': len(sources)}


def dynamic(path):
    table = output('readelf', '-dW', path)
    return {tag: re.findall(r'\(' + tag + r'\).*?\[(.*?)\]', table)
            for tag in ('NEEDED', 'SONAME', 'RPATH', 'RUNPATH')}


def symbols(path):
    rows = output('readelf', '--dyn-syms', '--wide', path)
    for line in rows.splitlines():
        fields = line.split()
        if len(fields) >= 8 and re.fullmatch(r'\d+:', fields[0]):
            _, _, _, kind, binding, visibility, section, name = fields[:8]
            if binding in ('GLOBAL', 'WEAK', 'UNIQUE') and visibility in ('DEFAULT', 'PROTECTED'):
                yield kind, binding, section, name


def check_export_names(exports):
    require_exact('Host SIM versioned exports', set(exports), {(FACTORY + '@@' + VERSION), VERSION})


def runtime_paths(path):
    env = {key: value for key, value in os.environ.items()
           if not key.startswith('LD_') and key not in {'ASAN_OPTIONS', 'TSAN_OPTIONS'}}
    rows = output('ldd', path, env=dict(env, LC_ALL='C'))
    paths = {}
    for line in rows.splitlines():
        line = line.strip()
        if line.startswith('linux-vdso.so.1 '):
            continue
        match = re.fullmatch(r'(?:(\S+) => )?(/\S+) \(0x[\da-f]+\)', line)
        if not match:
            raise ValueError(f'Could not resolve dependency of {path.name}: {line}')
        name, location = match.groups()
        paths[name or Path(location).name] = Path(location).resolve()
    return paths


def check_dependencies(needed, runtime, consumer=False):
    allowed = RUNTIMES | ({LIBRARY} if consumer else set())
    unexpected = (set(needed) | set(runtime)) - allowed
    if unexpected:
        raise ValueError(f'Unapproved ELF dependencies: {sorted(unexpected)}')
    if set(needed) - set(runtime):
        raise ValueError('DT_NEEDED dependencies missing from loader closure')
    if consumer and LIBRARY not in needed:
        raise ValueError('Shared test lacks the SIM DT_NEEDED edge')


def versions(name):
    yield name.replace('@@', '@')
    if '@@' in name:
        yield name.split('@@', 1)[0]


def check_imports(undefined, providers):
    resolved = {}
    for binding, name in undefined:
        if name in providers:
            resolved[name] = providers[name]
        elif binding == 'WEAK' and name in WEAK_CRT:
            resolved[name] = 'optional weak CRT marker'
        else:
            raise ValueError(f'Illegal external reference without approved provider: {name}')
    return resolved


def link_arguments(build, target):
    commands = output('ninja', '-C', build, '-t', 'commands', target).splitlines()
    args = shlex.split(commands[-1].split(' && ', 1)[0])
    if '-o' not in args or Path(args[args.index('-o') + 1]).name != target + '.linking':
        raise ValueError(f'Missing expected Ninja link action for {target}')
    return args


def check_link_inputs(production_objects, library_objects, consumer_inputs):
    require_exact('SIM library linked object files', library_objects, production_objects)
    duplicates = production_objects & consumer_inputs
    if duplicates:
        raise ValueError(f'Shared test embeds production objects: {sorted(duplicates)}')
    allowed_consumer_archives = {'liblibgoogletest.a', 'liblibgooglemock.a'}
    archives = {Path(path).name for path in consumer_inputs if path.endswith('.a')}
    require_exact('Shared test archive inputs', archives, allowed_consumer_archives)


def check_consumer_sources(consumer_sources, production_sources):
    """Reject a test executable that compiles a Target production source into its own objects.

    GN names an object after the target that compiles it, so a second copy of a production source in the
    executable never shares an object path with the SO; the source path is the identity that must stay unique.
    """
    embedded = sorted(set(consumer_sources) & set(production_sources))
    if embedded:
        raise ValueError(f'Shared test compiles Target production sources: {embedded}')


def object_sources(build, objects):
    """Return the MultiSIM-relative source of each object compiled for a link; other sources are omitted."""
    sources = set()
    for row in json.loads((build / 'compile_commands.json').read_text()):
        args = shlex.split(row['command'])
        if '-o' not in args or args[args.index('-o') + 1] not in objects:
            continue
        source = (Path(row['directory']) / row['file']).resolve()
        if source.is_relative_to(SOURCE):
            sources.add(source.relative_to(SOURCE).as_posix())
    return sources


def check_compile_options(command, source):
    args = shlex.split(command)
    features = target_compile_effect(command)
    pic = [arg.lower() for arg in args if arg in ('-fPIC', '-fpic', '-fno-PIC', '-fno-pic')]
    visibility = [arg for arg in args if arg.startswith('-fvisibility=')]
    standard = [arg for arg in args if arg.startswith('-std=')]
    if (any(value is not False for value in features.values()) or pic[-1:] != ['-fpic']
            or visibility[-1:] != ['-fvisibility=hidden'] or standard[-1:] != ['-std=c++17']
            or any('/test/' in argument or 'googletest' in argument or 'googlemock' in argument
                   for argument in args if argument.startswith('-I'))):
        raise ValueError(f'Shared SIM compile options conflict with the production contract: {source}')


def verify_ninja_compile_commands(build, target, objects, sanitizer=None):
    commands = output('ninja', '-C', build, '-t', 'commands', target).splitlines()
    compiled = {}
    for command in commands:
        args = shlex.split(command)
        if '-c' not in args or '-o' not in args:
            continue
        obj = args[args.index('-o') + 1]
        if obj not in objects:
            continue
        source = (build / args[args.index('-c') + 1]).resolve()
        if source != SOURCE / objects[obj] or not (build / obj).is_file():
            raise ValueError(f'Missing or mismatched actual SIM compile input: {obj}')
        check_compile_options(command, objects[obj])
        if sanitizer and f'-fsanitize={sanitizer}' not in args:
            raise ValueError(f'Uninstrumented SIM compile input in {sanitizer} profile: {obj}')
        compiled[obj] = command
    require_exact('SIM production Ninja CXX commands', set(compiled), set(objects))
    return compiled


def compile_inputs(build, library_inputs):
    database = json.loads((build / 'compile_commands.json').read_text())
    by_object = {}
    for row in database:
        args = shlex.split(row['command'])
        obj = args[args.index('-o') + 1] if '-o' in args else None
        if obj not in library_inputs:
            continue
        source = (Path(row['directory']) / row['file']).resolve()
        if not source.is_relative_to(SOURCE):
            raise ValueError(f'Shared production link input comes from outside MultiSIM: {source}')
        relative = source.relative_to(SOURCE).as_posix()
        check_compile_options(row['command'], relative)
        by_object[obj] = relative
    return by_object


def verify_host_binary(build, consumer_target=CONSUMER):
    sources = set(check_target_sources())
    check_host_build(build, HOST_ROOT)
    shared_path, test_path = build / LIBRARY, build / consumer_target
    library = dynamic(shared_path)
    consumer = dynamic(test_path)
    require_exact('SIM SONAME', set(library['SONAME']), {LIBRARY})
    profile = (build / 'args.gn').read_text()
    configured = {name for name, enabled in re.findall(r'^host_(asan|tsan) *= *(true|false)$', profile, re.M)
                  if enabled == 'true'}
    if len(configured) > 1:
        raise ValueError('SIM sanitizer profiles are mutually exclusive')
    selected_runtime = {f'libclang_rt.{name}-x86_64.so' for name in configured}
    paths = re.findall(r'^host_sanitizer_runtime_dir *= *("(?:[^"\\]|\\.)*")$', profile, re.M)
    runtime_dirs = {json.loads(path) for path in paths}
    if len(runtime_dirs) != len(configured):
        raise ValueError('Shared SIM sanitizer runtime search path lacks an exact configured directory')
    for desc, elf, expected in (
            ('library', library, runtime_dirs), ('test', consumer, runtime_dirs | {'$ORIGIN'})):
        require_exact(f'Shared {desc} runtime search path',
                      {path for row in elf['RUNPATH'] + elf['RPATH'] for path in row.split(':')}, expected)
    rt = runtime_paths(shared_path)
    crt = runtime_paths(test_path)
    check_dependencies(library['NEEDED'], rt)
    check_dependencies(consumer['NEEDED'], crt, consumer=True)
    if not crt[LIBRARY].samefile(shared_path):
        raise ValueError(f'Shared executable resolves SIM to an unexpected file: {crt[LIBRARY]}')

    factory_exports, undefined = [], []
    for _, binding, section, name in symbols(shared_path):
        if section == 'UND':
            undefined.append((binding, name))
        else:
            factory_exports.append(name)
    check_export_names(factory_exports)
    if [('GLOBAL', FACTORY + '@' + VERSION)] != [
            (binding, name) for _, binding, section, name in symbols(test_path)
            if section == 'UND' and name.startswith(FACTORY)]:
        raise ValueError('Shared test must import the versioned factory symbol')
    providers = {}
    for provider, path in rt.items():
        for _, _, section, name in symbols(path):
            if section != 'UND':
                for symbol in versions(name):
                    providers.setdefault(symbol, provider)
    reference_providers = check_imports(undefined, providers)

    link = link_arguments(build, LIBRARY)
    test_link = link_arguments(build, consumer_target)
    if '-Wl,-z,defs' not in link or any('allow-shlib-undefined' in arg or 'unresolved-symbols' in arg for arg in link):
        raise ValueError('Shared SIM link must enforce complete definition closure')
    supplied = {arg for arg in link if not arg.startswith('-') and arg.endswith(('.o', '.a', '.so'))}
    objects = compile_inputs(build, supplied)
    require_exact('SIM SO compiled source membership', set(objects.values()), sources)
    if len(objects) != len(sources):
        raise ValueError('Duplicate compiled source in SIM SO linker input')
    test_inputs = {arg for arg in test_link if not arg.startswith('-') and arg.endswith(('.o', '.a', '.so'))}
    check_link_inputs(set(objects), supplied, test_inputs)
    check_consumer_sources(object_sources(build, test_inputs), sources)
    allowed_objects = (consumer_target + '.', 'test_entry.')
    if consumer_target == REPLACEMENT_CONSUMER:
        allowed_objects += (
            'replacement_cmi.core_manager_inner.o',
            'replacement_core_consumer.core_service_sim.o',
            'replacement_core_consumer.multi_sims_capability_manager.o',
            'replacement_core_consumer.telephony_permission.o',
            'scheduler_boundaries.',
        )
        cmi_inputs = {file for file in test_inputs if Path(file).name.endswith('.core_manager_inner.o')}
        require_exact('Replacement CMI object', {Path(file).name for file in cmi_inputs},
                      {'replacement_cmi.core_manager_inner.o'})
        if (build / LEGACY_REPLACEMENT_CONSUMER).is_file():
            legacy_link = link_arguments(build, LEGACY_REPLACEMENT_CONSUMER)
            require_exact('CMI object shared by the replacement consumers', {
                file for file in legacy_link if Path(file).name.endswith('.core_manager_inner.o')}, cmi_inputs)
            if any(Path(file).name == LIBRARY for file in legacy_link):
                raise ValueError('Legacy replacement executable links the Target SIM library')
            legacy_names = output('nm', '-C', '--defined-only', build / LEGACY_REPLACEMENT_CONSUMER)
            check_cmi_symbols(legacy_names, ROLE_CMI_METHODS)
    for file in test_inputs:
        if file.endswith('.o') and not Path(file).name.startswith(allowed_objects):
            raise ValueError(f'Unexpected shared test object: {file}')

    shared_names = output('nm', '-C', '--defined-only', shared_path)
    if HOST_IMPLEMENTATIONS.search(shared_names):
        raise ValueError('SIM SO defines a host implementation or a test replacement')
    test_names = output('nm', '-C', '--defined-only', test_path)
    if re.search(r'MultiSim::(?:CreateCoreSimModule\(|CreateSimServiceModule\(|SimModule::|SimAssignmentService::)',
                 test_names):
        raise ValueError('Shared executable defines production graph implementation')
    if consumer_target == REPLACEMENT_CONSUMER:
        check_cmi_symbols(test_names, ROLE_CMI_METHODS + (
            'OHOS::Telephony::CoreManagerInner::QueryImsSwitch(int, int&)',
            'OHOS::Telephony::CoreManagerInner::GetInstance()::instance'))
        if 'SimAssignmentService::ReadManagerRoleSlot(' not in shared_names:
            raise ValueError('SIM SO does not contain the Manager role projection')
        if re.search(r'(?:MultiSim::SimTopologyService::|MultiSim::SimAccountStoreAdapter::|Telephony::SimManager::)',
                     test_names):
            raise ValueError('Replacement ELF contains a second SIM business implementation')
    for elf in (library, consumer):
        require_exact('Shared sanitizer runtime',
                      {name for name in elf['NEEDED'] if name.startswith('libclang_rt.')}, selected_runtime)
    for name in selected_runtime:
        if rt[name] != crt[name] or rt[name].parent not in {Path(path).resolve() for path in runtime_dirs}:
            raise ValueError(f'Both SIM ELF images must use the configured sanitizer runtime: {name}')
    sanitizer = {'libclang_rt.asan-x86_64.so': 'address', 'libclang_rt.tsan-x86_64.so': 'thread'}
    mode = sanitizer[next(iter(selected_runtime))] if selected_runtime else None
    if mode and (f'-fsanitize={mode}' not in link or f'-fsanitize={mode}' not in test_link):
        raise ValueError(f'Missing shared sanitizer link option: {mode}')
    compiled = verify_ninja_compile_commands(build, LIBRARY, objects, mode)
    maps = {}
    for target in (LIBRARY, consumer_target):
        path = build / (target.removesuffix('.so') + '.map')
        text = path.read_text()
        members = set(re.findall(r'(\S+\.a)\(([^)]+)\)', text))
        if target == LIBRARY and any(
                not (mode == 'address' and Path(archive).name == 'libclang_rt.asan_static-x86_64.a'
                     and Path(archive).resolve().parent in {Path(path).resolve() for path in runtime_dirs})
                and not re.fullmatch(r'lib(?:clang_rt\.profile-x86_64|c_nonshared|gcc|gcc_eh)\.a', Path(archive).name)
                for archive, _ in members):
            raise ValueError(f'Unexpected archive member in SIM link map: {sorted(members)}')
        maps[target] = {'archive_members': sorted(members), 'file': path.name}

    return {
        'status': 'PASS',
        'product_target_static': verify_product_target(sources),
        'toolchain': output('clang++', '--version').splitlines()[0],
        'library': {'bytes': shared_path.stat().st_size,
                    'elf': output('readelf', '-hW', shared_path), **library},
        'consumer': consumer,
        'versioned_exports': sorted(factory_exports),
        'reference_providers': reference_providers,
        'runtime_closure': {name: str(path) for name, path in rt.items()},
        'consumer_runtime_closure': {name: str(path) for name, path in crt.items()},
        'sim_link_input_sources': objects,
        'consumer_link_inputs': sorted(test_inputs),
        'link_maps': maps,
        'verified_ninja_compile_units': len(compiled),
        'sanitizer': mode,
        'logical_only': TARGET_LOGICAL_ONLY,
        'ninja_link': link,
        'ninja_consumer_link': test_link,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', nargs='?', type=Path)
    parser.add_argument('--json', type=Path)
    parser.add_argument('--replacement', action='store_true')
    args = parser.parse_args()
    if args.build:
        report = verify_host_binary(args.build.resolve(), REPLACEMENT_CONSUMER if args.replacement else CONSUMER)
        if args.json:
            args.json.write_text(json.dumps(report, indent=2, sort_keys=True) + '\n')
        print(f'SIM Host ELF boundary: PASS ({len(report["sim_link_input_sources"])} sources, '
              f'{len(report["reference_providers"])} resolved or classified imports)')
    else:
        report = verify_product_target(check_target_sources())
        print(f'SIM product GN declaration and common source manifest: PASS ({report["admitted_sources"]} CPP)')


if __name__ == '__main__':
    main()
