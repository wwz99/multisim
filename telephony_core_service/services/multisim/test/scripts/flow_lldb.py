"""Install Target flow breakpoints inside LLDB or CodeLLDB."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import subprocess

import lldb

TEST = Path(__file__).resolve().parents[1]
BREAKPOINTS = {}
SIM_LIBRARY = 'libtel_sim_service_host.so'


def expected_source(source):
    """Catalog paths are relative to services/multisim; Core and CMI entries climb out with ../../."""
    return os.path.normpath('services/multisim/' + source)


def needs_sim_library(executable):
    """Return the SIM SO image an executable loads at run time, or None when it links none.

    An executable that names the SO in DT_NEEDED but has no copy beside it cannot pin SO breakpoints,
    so that case is an error rather than a silent fallback to unresolved breakpoints.
    """
    library = executable.with_name(SIM_LIBRARY).resolve()
    dynamic = subprocess.run(['readelf', '-dW', str(executable)], capture_output=True, text=True, check=True).stdout
    if f'[{SIM_LIBRARY}]' not in dynamic:
        return None
    if not library.is_file():
        raise RuntimeError(f'Could not register {SIM_LIBRARY} beside {executable}')
    return library


def __lldb_init_module(debugger, _):
    debugger.HandleCommand(f'command script add -f {__name__}.install sim-flow-breakpoints')
    debugger.HandleCommand(f'command script add -f {__name__}.provenance sim-flow-provenance')


def emit(path, row):
    if path:
        with path.open('a', encoding='utf-8') as output:
            output.write(json.dumps(row) + '\n')


def provenance(debugger, command, result, _):
    """Print the loaded ELF identity in the Debug Console."""
    target = debugger.GetSelectedTarget()
    binary = Path(str(target.GetExecutable()))
    result.PutCString(json.dumps({
        'test_id': command.strip(),
        'binary': str(binary),
        'binary_sha256': hashlib.sha256(binary.read_bytes()).hexdigest(),
    }))


def on_hit(frame, location, _):
    breakpoint = location.GetBreakpoint()
    spec, evidence, batch = BREAKPOINTS[breakpoint.GetID()]
    line = frame.GetLineEntry()
    thread = frame.GetThread()
    stack = [{
        'symbol': caller.GetFunctionName(),
        'source': str(caller.GetLineEntry().GetFileSpec()) if caller.GetLineEntry().IsValid() else None,
        'line': caller.GetLineEntry().GetLine() if caller.GetLineEntry().IsValid() else None,
    } for caller in thread]
    row = {
        'event': 'hit', **spec, 'actual_symbol': frame.GetFunctionName(),
        'actual_source': str(line.GetFileSpec()) if line.IsValid() else None,
        'actual_line': line.GetLine() if line.IsValid() else None,
        'actual_module': str(frame.GetModule().GetFileSpec()), 'stack': stack,
    }
    emit(evidence, row)
    print(f'SIM flow hit {spec["symbol"]} at {row["actual_source"]}:{row["actual_line"]}', flush=True)
    if batch:
        breakpoint.SetEnabled(False)
        for index, caller in enumerate(stack):
            print(f'  #{index} {caller["symbol"]} at {caller["source"]}:{caller["line"]}', flush=True)
    return not batch


def configure(target, specs, result, evidence, batch, resolve_only):
    unresolved = []
    for index, spec in enumerate(specs, 1):
        symbol = spec['symbol']
        source = spec.get('source')
        module = spec.get('module')
        bp = target.BreakpointCreateByName(symbol, module) if module else target.BreakpointCreateByName(symbol)
        if not bp.GetNumLocations():
            # LLDB's name index misses functions whose mangled name carries an ABI tag, such as any
            # function returning std::string ("[abi:cxx11]"); match the same qualified name with the tag.
            target.BreakpointDelete(bp.GetID())
            pattern = '^' + re.escape(symbol) + r'(\[abi:[^]]+\])*(\(|$)'
            bp = target.BreakpointCreateByRegex(pattern, module) if module else target.BreakpointCreateByRegex(pattern)
        matches = []
        for location in bp:
            address = location.GetAddress()
            line = address.GetLineEntry()
            file = str(line.GetFileSpec()) if line.IsValid() else ''
            if source and not file.endswith('/' + expected_source(source)):
                location.SetEnabled(False)
                continue
            function = address.GetFunction()
            block = address.GetBlock()
            matches.append({
                'source': file, 'line': line.GetLine(),
                'optimized': bool(function.IsValid() and function.GetIsOptimized()),
                'inlined': bool(block.IsValid() and block.GetContainingInlinedBlock().IsValid()),
            })
        if matches:
            status = 'RESOLVED'
            if not resolve_only:
                BREAKPOINTS[bp.GetID()] = (spec, evidence, batch)
                error = bp.SetScriptCallbackFunction(__name__ + '.on_hit')
                if error is not None and error.Fail():
                    raise ValueError(error.GetCString())
        else:
            if bp.GetNumLocations():
                status = 'SYMBOL_WITHOUT_EXPECTED_SOURCE'
            elif target.FindFunctions(symbol).GetSize():
                status = 'SYMBOL_WITHOUT_EXECUTABLE_LOCATION'
            else:
                status = 'SYMBOL_UNRESOLVED'
        if not matches and spec['kind'] == 'production':
            unresolved.append(symbol)
        if resolve_only or not matches:
            target.BreakpointDelete(bp.GetID())
        emit(evidence, {'event': 'resolution', **spec, 'status': status, 'locations': matches})
        result.PutCString(f'{index}. {status} {symbol} ({len(matches)} locations)')
    return unresolved


def install(debugger, command, result, _):
    parser = argparse.ArgumentParser(prog='sim-flow-breakpoints', exit_on_error=False)
    parser.add_argument('test_id')
    parser.add_argument('--batch', action='store_true')
    parser.add_argument('--resolve-only', action='store_true')
    parser.add_argument('--evidence', type=Path)
    parser.add_argument('--boundary', action='append', default=[])
    try:
        args = parser.parse_args(shlex.split(command))
        target = debugger.GetSelectedTarget()
        catalog = json.loads((TEST / 'docs/test_flow_catalog.json').read_text())
        rows = {row['test_id']: row for row in catalog['tests']}
        test_id = args.test_id
        instance = re.fullmatch(r'(?:\w+/)?(\w+\.\w+)/\w+', test_id)
        if instance and rows.get(instance[1], {}).get('macro') == 'TEST_P':
            test_id = instance[1]
        row = rows.get(test_id)
        if not row or not row['breakpoints']:
            raise ValueError(f'{args.test_id}: no production breakpoint mapping')
        if row['binary_target'] != target.GetExecutable().GetFilename():
            raise ValueError(f'{args.test_id}: expected {row["binary_target"]}')
        specs = [{**spec, 'kind': 'production'} for spec in row['breakpoints']]
        # The SO is loaded only at process start; register its debug image so SO breakpoints resolve now
        # and pin every Target symbol to it. Core/CMI consumer symbols stay in the executable.
        library = needs_sim_library(Path(str(target.GetExecutable())))
        if library:
            if not target.AddModule(str(library), None, None).IsValid():
                raise ValueError(f'Could not register the shared SIM debug image: {library}')
            for spec in specs:
                if expected_source(spec['source']).startswith('services/multisim/'):
                    spec['module'] = library.name
        specs += [{'symbol': symbol, 'kind': 'boundary'} for symbol in args.boundary]
        unresolved = configure(target, specs, result, args.evidence, args.batch, args.resolve_only)
        if unresolved and not (args.batch or args.resolve_only):
            raise ValueError('unresolved production breakpoints: ' + ', '.join(unresolved))
    except (argparse.ArgumentError, OSError, SystemExit, ValueError) as error:
        result.SetError(str(error))
