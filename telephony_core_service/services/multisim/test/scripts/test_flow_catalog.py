#!/usr/bin/env python3
"""Generate and check Target flow metadata stored next to its GoogleTest declarations."""

import argparse
from collections import Counter
from functools import lru_cache
import json
from pathlib import Path
import re
import sys
from tempfile import TemporaryDirectory

from _paths import TEST
from build_replacement import TARGET
from run_gtest import discover, host_environment

DECLARATION = re.compile(
    r'^[ \t]*(TEST(?:_F|_P)?)\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)', re.MULTILINE)
BLOCK = re.compile(r'^[ \t]*// SIM_TEST_FLOW_BEGIN[ \t]*\n(.*?)^[ \t]*// SIM_TEST_FLOW_END[^\S\n]*$',
                   re.MULTILINE | re.DOTALL)
FIELD = re.compile(r'^\s*//\s*(\w+):[ \t]+(\S.*?)\s*$')
REQUIRED = {
    'id', 'business', 'preconditions', 'level', 'entry_type', 'production_entry',
    'production_source', 'call_chain', 'test_doubles', 'assertions', 'breakpoints',
    'coverage_boundary', 'binary_target',
}
ENTRY_TYPES = {
    'production_function_unit': {'direct_function'},
    'component_integration': {'direct_component', 'host_factory'},
    'service_integration': {'direct_service'},
    'object_graph_integration': {'module', 'formal_host_entry', 'host_factory'},
    'legacy_characterization': {'legacy'},
    'test_infrastructure': {'not_applicable'},
}
SYMBOL = re.compile(r'\w+(?:::\w+)*')
NAMESPACE = 'OHOS::Telephony::MultiSim::'
PRODUCT = TEST.parent
REPLACEMENT_CONSUMERS = {
    '../../frameworks/native/src/core_manager_inner.cpp',
    '../../services/core/src/core_service_sim.cpp',
}


def symbol_namespace(source):
    return 'OHOS::Telephony::' if source in REPLACEMENT_CONSUMERS else NAMESPACE


@lru_cache(maxsize=None)
def source_text(relative):
    path = (PRODUCT / relative).resolve()
    replacement_consumer = relative in REPLACEMENT_CONSUMERS
    if ((not path.is_relative_to(PRODUCT) and not replacement_consumer) or path.is_relative_to(TEST)
            or path.suffix not in {'.cpp', '.h'} or not path.is_file()):
        raise ValueError(f'invalid production source {relative}')
    return path.read_text()


def source_symbol(source, symbol):
    if not SYMBOL.fullmatch(symbol):
        raise ValueError(f'invalid production symbol {symbol}')
    text = source_text(source)
    pattern = r'^\s*[^{};\n]*\b' + re.escape(symbol) + r'\s*\('
    if source.endswith('.h') and '::' in symbol and not re.search(pattern, text, re.MULTILINE):
        owner, method = symbol.rsplit('::', 1)
        if re.search(r'\b(?:class|struct)\s+' + re.escape(owner) + r'\b[^;]*\{', text):
            pattern = r'^\s*[^{};\n]*\b' + re.escape(method) + r'\s*\('
    match = re.search(pattern, text, re.MULTILINE)
    if not match:
        raise ValueError(f'{source}: missing production symbol {symbol}')
    return text.count('\n', 0, match.end()) + 1


def parse_block(block, suite, case, macro, test_source, test_line):
    fields = {}
    for line in block.splitlines():
        entry = FIELD.fullmatch(line)
        if not entry or entry[1] in fields:
            raise ValueError(f'invalid or repeated flow field {line!r}')
        fields[entry[1]] = entry[2]
    if fields.keys() != REQUIRED:
        raise ValueError(f'flow fields missing {sorted(REQUIRED - fields.keys())} '
                         f'or unexpected {sorted(fields.keys() - REQUIRED)}')
    case_id = f'{suite}.{case}'
    if fields.pop('id') != case_id:
        raise ValueError(f'flow id must match GoogleTest declaration {case_id}')
    level, kind = fields['level'], fields['entry_type']
    if kind not in ENTRY_TYPES.get(level, set()) or fields['binary_target'] not in TARGET:
        raise ValueError(f'invalid entry type, level or binary for {case_id}')
    entry = fields['production_entry']
    source = fields['production_source']
    specs = fields.pop('breakpoints')
    locations = []
    if kind == 'not_applicable':
        if {entry, source, specs, fields['call_chain']} != {'N/A'}:
            raise ValueError('infrastructure tests use N/A for production metadata')
    else:
        # Symbols are resolved but not line-pinned: production edits must not regenerate this catalog.
        source_symbol(source, entry)
        if fields['call_chain'].split(' → ')[0].split(' ⇢ ')[0] != entry:
            raise ValueError('call chain must start at the production entry')
        for spec in specs.split(' | '):
            path, delimiter, symbol = spec.partition('#')
            if not delimiter:
                raise ValueError(f'breakpoint must be source#symbol: {spec}')
            source_symbol(path, symbol)
            locations.append({'source': path, 'symbol': symbol_namespace(path) + symbol})
        if locations[0]['symbol'] != symbol_namespace(source) + entry or locations[0]['source'] != source:
            raise ValueError('first breakpoint must be the production entry')
        if len({x['symbol'] for x in locations}) != len(locations):
            raise ValueError('duplicate production breakpoint')
    return {
        'test_id': case_id, 'macro': macro, 'test_source': test_source, 'test_line': test_line,
        'breakpoints': locations, **fields,
    }


def load_flows(directory=TEST / 'cases/target'):
    rows = {}
    for path in sorted(directory.rglob('*.cpp')):
        source = path.read_text()
        blocks = list(BLOCK.finditer(source))
        declarations = list(DECLARATION.finditer(source))
        if not (len(blocks) == len(declarations) == source.count('// SIM_TEST_FLOW_BEGIN')
                == source.count('// SIM_TEST_FLOW_END')):
            raise ValueError(f'{path.relative_to(TEST)}: {len(declarations)} test declarations, '
                             f'{len(blocks)} valid flow blocks')
        for block, test in zip(blocks, declarations):
            macro, suite, case = test.groups()
            line = source.count('\n', 0, test.start(1)) + 1
            relative = path.relative_to(TEST).as_posix()
            try:
                if block.end() > test.start(1) or source[block.end():test.start(1)].strip():
                    raise ValueError('flow block must immediately precede its declaration')
                row = parse_block(block[1], suite, case, macro, relative, line)
                if row['test_id'] in rows:
                    raise ValueError(f'duplicate test ID {row["test_id"]}')
                rows[row['test_id']] = row
            except ValueError as error:
                raise ValueError(f'{relative}:{line}: {error}') from error
    return rows


def registered_id(case, declarations):
    if case in declarations:
        return case
    match = re.fullmatch(r'(?:\w+/)?(\w+\.\w+)/\w+', case)
    if match and match[1] in declarations and declarations[match[1]]['macro'] == 'TEST_P':
        return match[1]
    return case


def check_binary(rows, binary, profiles):
    expected = {key: value for key, value in rows.items() if value['binary_target'] == binary.name}
    discovered, _ = discover(binary, '*', host_environment(binary, profiles), 60)
    observed = {registered_id(case, expected) for case in discovered}
    missing = expected.keys() - observed
    unexpected = observed - expected.keys()
    if missing or unexpected:
        raise ValueError(f'{binary.name}: missing {sorted(missing)}; unexpected {sorted(unexpected)}')
    print(f'{binary.name}: {len(discovered)} GoogleTest IDs match {len(expected)} annotated declarations')


def markdown(rows):
    code = chr(96)
    lines = [
        '# Target 测试流程追溯', '',
        '此页由 scripts/test_flow_catalog.py 从测试源码生成。修改用例旁的流程块后重新生成。'
        '箭头标记主要生产路径。后续输入/回执另起一段。分支由各用例的输入决定。', '',
        '| 测试层级 | 用例 |', '| --- | ---: |',
    ]
    for level, count in sorted(Counter(row['level'] for row in rows).items()):
        lines.append(f'| {code}{level}{code} | {count} |')
    lines += ['', '结构化字段与断点映射见 [test_flow_catalog.json](test_flow_catalog.json)。', '']
    for row in rows:
        test = f'../{row["test_source"]}#L{row["test_line"]}'
        location = f'../../{row["production_source"]}'
        entry = f'[{code}{row["production_entry"]}{code}]({location})' if row['breakpoints'] else 'N/A'
        lines += [
            f'### {code}{row["test_id"]}{code}', '',
            f'[测试源码]({test}) · {entry} · {row["level"]} · {row["binary_target"]}', '',
            f'- 业务与输入　{row["business"]}。{row["preconditions"]}',
            f'- 生产路径　{row["call_chain"]}',
            f'- 替身　{row["test_doubles"]}',
            f'- 断言　{row["assertions"]}',
            f'- 边界　{row["coverage_boundary"]}',
            '- 断点　' + (' → '.join(
                f'[{code}{item["symbol"].removeprefix(NAMESPACE)}{code}](../../{item["source"]})'
                for item in row['breakpoints']) or 'N/A'), '',
        ]
    return "\n".join(lines).rstrip() + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true', help='Compare sources with checked-in generated files')
    parser.add_argument('--case', help='show one exact Target test ID without generating files')
    parser.add_argument('--binary', type=Path, action='append', default=[], help='Also check a Target ELF listing')
    args = parser.parse_args()
    if args.case is not None:
        if args.binary or args.check:
            parser.error('--case is read-only and cannot run a check')
        rows = load_flows()
        if args.case not in rows:
            parser.error('unknown Target test ID, use the exact source declaration')
        print(json.dumps(rows[args.case], ensure_ascii=False, indent=2))
        return 0
    try:
        rows = load_flows()
        if args.binary:
            with TemporaryDirectory(prefix='sim-flow-list-') as output:
                for binary in args.binary:
                    check_binary(rows, binary.resolve(), Path(output) / '%p.profraw')
        entries = [rows[key] for key in sorted(rows)]
        outputs = {
            TEST / 'docs/Test_Flow_Traceability.md': markdown(entries),
            TEST / 'docs/test_flow_catalog.json': json.dumps(
                {'schema_version': 2, 'tests': entries}, ensure_ascii=False, indent=2) + '\n',
        }
        for path, content in outputs.items():
            if args.check:
                if not path.is_file() or path.read_text() != content:
                    raise ValueError(f'{path.relative_to(TEST)} needs regeneration')
            else:
                path.write_text(content)
        print(f'Target flow catalog: PASS ({len(rows)} tests)')
    except (ValueError, RuntimeError) as error:
        sys.exit(str(error))


if __name__ == '__main__':
    main()
