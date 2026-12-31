#!/usr/bin/env python3
"""Check MultiSIM repository references without contacting external hosts."""

import argparse
from bisect import bisect_right
from collections import Counter
from functools import lru_cache
import html
import json
from pathlib import Path, PurePosixPath
import posixpath
import re
import subprocess
import sys
import unicodedata
from urllib.parse import unquote, urlsplit

from _paths import REPO

DOCS = 'telephony_core_service/docs/'
MODULE = 'telephony_core_service/services/multisim/'
ARCHIVE = DOCS + 'reference_archive/'
PRIMARY_DESIGN = 'SIM_Target_Architecture_Design_v1.2.md'
HISTORY_BASELINE = 'a05c2fee4381333798fe9f4502839393b372b0fe'
CPP = {'.c', '.cc', '.cpp', '.cxx', '.h', '.hh', '.hpp', '.hxx'}
TEXT = CPP | {'.md', '.markdown', '.gn', '.gni', '.json', '.yaml', '.yml', '.py', '.sh',
              '.txt', '.rst', '.adoc', '.patch', '.ini', '.toml', '.log'}
# Retired component-relative paths also used by older source comments.
RETIRED = {
    DOCS + PRIMARY_DESIGN,
    DOCS + 'SIM_Multisim_Source_Architecture_Detailed_Design.md',
    DOCS + 'AF2_Compatibility_Decisions_Approved_20261126.md',
    DOCS + 'SIM_Architecture_Layering_and_Migration_Design.md',
    DOCS + 'SIM_Target_Architecture_Design_v1.16.md',
    DOCS + 'SIM_Target_Architecture_Design_v1.17.md',
}
PROTECTED_TREES = {
    ARCHIVE + 'history/reviews/': ('R5', 'original architecture reviews'),
    ARCHIVE + 'history/pre_unification_20261015/': ('R5', 'pre-unification snapshot'),
    ARCHIVE + 'history/MultiSIM/': ('R5', 'original design inputs'),
    ARCHIVE + 'history/presentations/': ('R5', 'dated presentation inputs'),
    ARCHIVE + 'history/patches/': ('R6', 'original candidate patches'),
    MODULE + 'test/docs/archive/': ('R6', 'frozen test inputs and reports'),
    MODULE + 'test/docs/evidence/': ('R6', 'recorded test evidence'),
}
# Individual signed decisions and milestone records outside evidence directories.
PROTECTED_FILES = {
    ARCHIVE + 'architecture/AF2_Compatibility_Decisions_Approved_20261126.md',
    *(ARCHIVE + 'milestones/' + name for name in (
        'AF1_AF2_Implementation_Handoff_20261124.md',
        'AF1_Architecture_Design_Convergence_20261123.md',
        'AF1_Architecture_Final_Signoff_Package_20261124.md',
        'AF1_Part24_B1_P0_Design_Revision_20261123.md',
        'AF1_Part25_P0_2_Membership_Reaffirmation_Design_20261123.md',
        'AF1_Part26_Reload_Causal_Coverage_Design_20261124.md',
        'AF2_M9_Branch_Convergence_Report_20261129.md',
        'AF2_M9_Developer_Handoff_Acceptance_Report.md',
    )),
    ARCHIVE + 'execution/SIM_Refactor_Execution_History_20261130.md',
    ARCHIVE + 'execution/SIM_Migration_Batch_2E_2G_Status_Audit.md',
    ARCHIVE + 'migration/SIM_Directory_Migration_20261112.md',
    ARCHIVE + 'coding_standard/MultiSIM Target C++ 编码规范统一整改汇总.md',
    ARCHIVE + 'test_engineering/Host_Lifecycle_L3_Report_20261120.md',
    ARCHIVE + 'test_engineering/af2/T1_Account_Discovery_Host_Report_20261123.md',
    MODULE + 'test/docs/Test_Architecture_Inventory.json',
    MODULE + 'test/docs/Test_Architecture_Migration.json',
    MODULE + 'test/docs/Test_Architecture_Followups_20261116.json',
    MODULE + 'test/docs/Full_Replacement_Migration.json',
    # Upstream_Sync_Test_Adaptation.json is actively checked byte-for-byte by check_upstream_sync.py
    # and updated when approved local Legacy repairs (e.g. LD-10/LD-16 in c9e21822a) refresh provenance.
    *(ARCHIVE + 'coding_standard/' + name for name in (
        'MultiSIM_Code_Comment_Enrichment_Audit_20261207.md',
        'MultiSIM_Naming_Governance_Audit_20261204.md',
        'MultiSIM 全仓 C++ 编码规范符合性审计报告.md',
        'MultiSIM 全仓编码规范问题明细与整改任务清单.md',
        'MultiSIM_CPP_Audit_Inventory.md',
    )),
}

HASH_INPUTS = {
    MODULE + 'test/cases/architecture/directory_migration_20261112.json',
    MODULE + 'test/cases/architecture/source_migration.json',
}

HISTORICAL_LITERALS = {
    # The original broken path is the subject of this published audit row.
    (ARCHIVE + 'test_engineering/SetPrimarySlotId_系统测试用例设计说明书_v6.0.md',
     'docs/' + PRIMARY_DESIGN,
     '| `primary_switch_plan.cpp` 头部说明 | 引用整理前 '),
    (ARCHIVE + 'execution/SIM_Migration_Change_Report.md',
     'reference_archive/tasks/SIM_Multisim_Migration_Development_Guide.md', '| 迁移总览与提示词 |'),
    (ARCHIVE + 'execution/SIM_Migration_Change_Report.md',
     'reference_archive/tasks/SIM_Multisim_Migration_Change_Report.md', '| 变化报告 |'),
}

FENCE = re.compile(r'^ {0,3}(`{3,}|~{3,})(.*)$')
DESTINATION = r'<([^>\n]+)>|((?:\\.|[^\s()\\]|\([^()\n]*\))+)'
TITLE = r"""(?:[ \t]+(?:"[^"\n]*"|'[^'\n]*'|\([^()\n]*\)))?"""
INLINE = re.compile(r'(?<!\\)\[(?:\\.|[^\[\]\\\n]|\[[^\]\n]*\])*\]\(\s*(?:'
                    + DESTINATION + r')' + TITLE + r'\s*\)')
DEFINITION = re.compile(r'^ {0,3}\[([^\]\n]+)\]:(?:[ \t]*\n {1,3}|[ \t]*)(?:' + DESTINATION + r')' + TITLE + r'[ \t]*$', re.M)
REFERENCE = re.compile(r'(?<!\\)\[([^\]\n]+)\](?:\[([^\]\n]*)\])?(?!\()')
HTML_LINK = re.compile(r'''<(?:a|img)\b[^>]*?\b(?:href|src)\s*=\s*["']([^"']+)["']''', re.I)
CODE_SPAN = re.compile(r'(`+)([^\n]*?)\1(?!`)')
DOCUMENT_PATH = re.compile(
    r'(?<![\w./%-])(?:[\w.%~@+-]+/)+[\w.%~@+-]+\.(?:md|markdown|rst|adoc)(?:#[\w.%~@+:-]+)?'
    r'(?![\w/])', re.I)
DOC_EXTENSION = re.compile(r'\.(?:md|markdown|rst|adoc)\b', re.I)
QUOTED_PATH = re.compile(
    r"""(["'`])([\w.%~@+/ -]+?\.(?:md|markdown|rst|adoc)(?:#[^"'`\s]+)?)\1""", re.I)
FILENAME = re.compile(r'(?<![\w./%-])[\w.%~-]+\.(?:md|markdown|rst|adoc)(?![\w/.])', re.I)
PINNED = re.compile(r'^[0-9a-f]{40}$')
CPP_COMMENTS = re.compile(
    r"""(?:u8|[uUL])?R"(?P<delimiter>[^\s()\\]{0,16})\(.*?\)(?P=delimiter)" """
    r"""| "(?:\\.|[^"\\])*" | '(?:\\.|[^'\\])*' """
    r"""| (?P<comment>//[^\n]*|/\*.*?\*/)""", re.S | re.X)
CONFIG_VALUE = re.compile(r"""
    (?:[\w.-]+|"[\w.-]+"|'[\w.-]+')\s*:\s*
    (?:"([^"\n]+)"|'([^'\n]+)'|([\w.%~@+/#-]+))
""", re.X)
CONFIG_PATH = re.compile(r'[\w.%~@+ /-]+\.(?:md|markdown|rst|adoc)(?:#[\w.%~@+:-]+)?', re.I)
LIST_START = re.compile(r'^ {0,3}(?:[-+*]|\d+[.)])[ \t]+')
ANCHOR = re.compile(r'''\b(?:id|name)\s*=\s*["']([^"'\s]+)["']''', re.I)


def protection(name):
    if name in HASH_INPUTS:
        return 'R6', 'original layout inputs and hashes'
    if name in PROTECTED_FILES:
        return 'R5', 'signed decision or dated baseline record'
    for prefix, reason in PROTECTED_TREES.items():
        if name.startswith(prefix):
            return reason
    if name.endswith('.patch'):
        return 'R6', 'original patch'
    return None


def in_scope(name):
    return name in {'AGENTS.md', 'README.md', 'telephony_core_service/AGENTS.md'} or name.startswith((DOCS, MODULE))


def markdown_body(source):
    """Preserve line numbers while masking fenced blocks, comments and indented code."""
    def blank(match):
        return re.sub(r'[^\n]', ' ', match[0])

    lines = []
    fence = None
    list_indent = 0
    for line in source.splitlines(keepends=True):
        marker = FENCE.match(line)
        if fence is None and marker:
            fence = marker[1]
        elif fence and marker and marker[1].startswith(fence) and not marker[2].strip():
            lines.append('\n' if line.endswith('\n') else '')
            fence = None
            continue
        list_item = LIST_START.match(line)
        indentation = len(line) - len(line.lstrip(' '))
        if not fence and list_item:
            list_indent = list_item.end()
        elif not fence and line.strip() and indentation < list_indent:
            list_indent = 0
        is_code = indentation >= list_indent + 4 or line.startswith('\t')
        lines.append(('\n' if line.endswith('\n') else '') if fence or is_code else line)
    return re.sub(r'<!--.*?-->', blank, ''.join(lines), flags=re.S)


def github_slug(text):
    text = HTML_TAG.sub('', text)
    text = re.sub(r'!?\[([^]]*)\]\([^)]*\)', r'\1', text)
    text = html.unescape(text).replace('`', '').lower()
    return ''.join(c if c != ' ' else '-' for c in text
                   if c in '-_ ' or unicodedata.category(c)[0] in 'LMN')


HTML_TAG = re.compile(r'<[^>]*>')


def markdown_anchors(source):
    body = markdown_body(source)
    anchors = {html.unescape(anchor) for tag in HTML_TAG.findall(body) for anchor in ANCHOR.findall(tag)}
    generated = set()
    headings = re.finditer(r'^ {0,3}#{1,6}[ \t]+(.+?)\s*#*\s*$|^([^\n]+)\n {0,3}(?:=+|-+)[ \t]*$', body, re.M)
    for match in headings:
        base = github_slug((match[1] or match[2]).strip())
        slug = base
        suffix = 0
        while slug in generated:
            suffix += 1
            slug = f'{base}-{suffix}'
        generated.add(slug)
    return anchors | generated


def key(label):
    return ' '.join(label.casefold().split())


def markdown_links(body):
    definitions = {}
    for match in DEFINITION.finditer(body):
        definitions.setdefault(key(match[1]), match[2] or match[3])
    body = DEFINITION.sub(lambda m: re.sub(r'[^\n]', ' ', m[0]), body)
    code = [(span.start(), span.end()) for span in CODE_SPAN.finditer(body)]

    def inside(position, spans, starts):
        index = bisect_right(starts, position) - 1
        return index >= 0 and position < spans[index][1]

    code_starts = [start for start, _ in code]
    # Keep destinations even when link labels contain code spans.
    links = [(m, m[1] or m[2]) for m in INLINE.finditer(body) if not inside(m.start(), code, code_starts)]
    inline = [(match.start(), match.end()) for match, _ in links]
    inline_starts = [start for start, _ in inline]
    spans = sorted(inline + [(start, end) for start, end in code if not inside(start, inline, inline_starts)])
    pieces = []
    cursor = 0
    for start, end in spans:
        pieces.append(body[cursor:start])
        pieces.append(re.sub(r'[^\n]', ' ', body[start:end]))
        cursor = end
    body = ''.join(pieces) + body[cursor:]
    links.extend((match, match[1]) for match in HTML_LINK.finditer(body))
    for match in REFERENCE.finditer(body):
        label = match[2] or match[1]
        if key(label) in definitions:
            links.append((match, definitions[key(label)]))
    return links


def literal_references(line, *, historical=False):
    if not DOC_EXTENSION.search(line):
        return
    quoted = list(QUOTED_PATH.finditer(line))
    for match in quoted:
        if '/' in match[2] or historical:
            yield match[2]
    for match in DOCUMENT_PATH.finditer(line):
        if not any(span.start() < match.start() < span.end() for span in quoted):
            yield match[0].rstrip(':')
    if historical:
        for match in FILENAME.finditer(line):
            if not any(span.start() < match.start() < span.end() for span in quoted):
                yield match[0]


def cpp_references(source):
    for match in CPP_COMMENTS.finditer(source):
        if match['comment'] and DOC_EXTENSION.search(match['comment']):
            start = source.count('\n', 0, match.start()) + 1
            for index, line in enumerate(match['comment'].splitlines(), start):
                for target in literal_references(line):
                    yield index, target, 'literal'


def configuration_references(line):
    for match in CONFIG_VALUE.finditer(line):
        target = next(value for value in match.groups() if value is not None)
        if CONFIG_PATH.fullmatch(target):
            yield target


def references(name, source, historical):
    suffix = PurePosixPath(name).suffix.lower()
    if suffix in {'.md', '.markdown'}:
        body = markdown_body(source)
        found = set()
        for match, target in markdown_links(body):
            line = body.count('\n', 0, match.start()) + 1
            found.add((line, target))
            yield line, target, 'link'
        for index, line in enumerate(body.splitlines(), 1):
            if historical:
                candidates = literal_references(line, historical=True)
            else:
                quoted = [span[2] for span in CODE_SPAN.finditer(line)
                          if QUOTED_PATH.fullmatch('`' + span[2] + '`') and '/' in span[2]]
                retired = [target for target in literal_references(line)
                           if any(path in RETIRED for path in candidate_paths(name, target, 'literal'))]
                candidates = dict.fromkeys(quoted + retired)
            for target in candidates:
                if (index, target) in found:
                    continue
                if any(name == file and target == path and line.startswith(prefix)
                       for file, path, prefix in HISTORICAL_LITERALS):
                    yield index, target, 'historical quote'
                else:
                    yield index, target, 'literal'
        return
    if suffix in CPP:
        yield from cpp_references(source)
        return
    for index, line in enumerate(source.splitlines(), 1):
        if not DOC_EXTENSION.search(line):
            continue
        links = {}
        if suffix in {'.json', '.yaml', '.yml'}:
            links.update((target, 'link') for _, target in markdown_links(line) if '](' in line)
            links.update((target, 'config') for target in configuration_references(line))
        for target, kind in links.items():
            yield index, target, kind
        for target in literal_references(line, historical=bool(historical)):
            if target not in links:
                yield index, target, 'literal'


def git_paths(root):
    output = subprocess.check_output(['git', 'ls-files', '-z', '--cached'], cwd=root)
    return {path.decode('utf-8') for path in output.split(b'\0') if path}


def candidate_paths(name, path, kind):
    if not path:
        return [name]
    if path.startswith('/'):
        return [posixpath.normpath(path.lstrip('/'))]
    relative = posixpath.normpath(posixpath.join(posixpath.dirname(name), path))
    if kind == 'link' or path.startswith(('./', '../')):
        return [relative]
    if path.startswith('telephony_core_service/'):
        return [posixpath.normpath(path)]
    if path.startswith(('docs/', 'services/')):
        roots = [relative]
        if name.startswith(MODULE + 'test/') and PurePosixPath(name).suffix not in CPP:
            roots.append(posixpath.normpath(MODULE + 'test/' + path))
        return roots + [posixpath.normpath('telephony_core_service/' + path)]
    if path.startswith('reference_archive/') and name.startswith(DOCS):
        return [relative, posixpath.normpath(DOCS + path)]
    if kind == 'config' and name == DOCS + 'SIM_Migration_Tasks.json' and path == 'AGENTS.md':
        # development_guide.path_base is the telephony_core_service directory.
        return ['telephony_core_service/AGENTS.md']
    if path.startswith('test/'):
        return [relative, posixpath.normpath(MODULE + path)]
    return [relative]


def check(root, tracked, historical_names, history_root=None):
    existing = {p for p in tracked if (root / p).is_file()
                and (root / p).resolve().is_relative_to(root)}
    directories = {parent.as_posix() for p in existing for parent in PurePosixPath(p).parents}
    rows = []
    scanned = 0

    @lru_cache
    def anchors(path):
        return markdown_anchors((root / path).read_text(encoding='utf-8', errors='replace'))

    @lru_cache
    def line_count(path):
        return len((root / path).read_bytes().splitlines())

    @lru_cache
    def has_historical_target(revision, path):
        result = subprocess.run(['git', 'cat-file', '-t', f'{revision}^{{commit}}:{path}'],
                                cwd=history_root or root, capture_output=True)
        return result.returncode == 0 and result.stdout.strip() in {b'blob', b'tree'}

    for name in sorted(tracked):
        suffix = PurePosixPath(name).suffix.lower()
        if suffix not in TEXT and not PurePosixPath(name).name.startswith('README'):
            continue
        try:
            source = (root / name).read_text(encoding='utf-8')
        except (OSError, UnicodeError):
            if name in existing and in_scope(name):
                raise
            continue
        scanned += 1
        historical = protection(name) if name in historical_names else None
        for line, target, kind in references(name, source, historical):
            classification = resolve(name, target, kind, existing, directories, anchors,
                                     line_count, historical, has_historical_target)
            if classification:
                category, reason = classification
                if not in_scope(name):
                    category = 'outside_scope'
                rows.append({'file': name, 'line': line, 'target': target, 'category': category, 'reason': reason})
    return {'tracked_files': len(tracked), 'scanned_text_files': scanned, 'references': rows}


def resolve(name, target, kind, existing, directories, anchors, line_count, historical, has_historical_target):
    target = html.unescape(re.sub(r'\\([() #])', r'\1', target))
    if not target or target.startswith('//'):
        return None
    try:
        parsed = urlsplit(target)
    except ValueError:
        return 'R2', 'invalid link'
    if kind == 'historical quote':
        return 'R5', 'old path quoted in a historical audit row'
    if parsed.scheme or parsed.netloc:
        github = parsed.netloc.lower() == 'github.com'
        parts = unquote(parsed.path).strip('/').split('/', 4)
        if not github or len(parts) != 5 or parts[:2] != ['zjuluowu', 'multisim'] or parts[2] not in {'blob', 'tree'}:
            return None
        if PINNED.fullmatch(parts[3]):
            if historical:
                return historical
            if has_historical_target(parts[3], parts[4]):
                return 'R5', 'fixed Git SHA'
            return 'R2', 'path or revision absent from local Git history'
        if parts[3] != 'main':
            return None
        path, kind = '/' + parts[4], 'link'
    else:
        path = unquote(parsed.path)
    if historical:
        return historical
    choices = candidate_paths(name, path, kind)
    resolved = next((p for p in choices if p in existing or p in directories), None)
    suffix = PurePosixPath(name).suffix
    category = 'R1' if suffix in CPP else 'R2'
    retired = any(p in RETIRED for p in choices)
    if retired and (not resolved or resolved in RETIRED):
        return category, 'retired path'
    if not resolved:
        if kind == 'literal' and not (
                path.startswith(('./', '../', 'telephony_core_service/', 'services/multisim/', 'test/docs/')) or
                path.startswith('docs/') and (suffix in CPP or name.startswith(MODULE + 'test/config/'))):
            return 'R7', 'literal path requires context'
        return category, 'missing path'
    fragment = unquote(parsed.fragment)
    if fragment and resolved in existing:
        text_line = re.fullmatch(r'L([1-9]\d*)(?:-L([1-9]\d*))?', fragment)
        if text_line:
            first, last = int(text_line[1]), int(text_line[2] or text_line[1])
            if not first <= last <= line_count(resolved):
                return category, 'invalid line anchor'
        elif PurePosixPath(resolved).suffix.lower() in {'.md', '.markdown'} and fragment not in anchors(resolved):
            return category, 'missing anchor'
    if PurePosixPath(name).suffix in CPP and resolved.startswith(ARCHIVE):
        return 'R4', 'source references an archived document'
    return 'R3', 'resolved'


def changed_historical_files(root, baseline, tracked_at_baseline):
    output = subprocess.check_output(['git', 'diff', '--name-only', '--no-renames', '-z', baseline, '--'], cwd=root)
    return sorted(name for name in output.decode().split('\0')
                  if name in tracked_at_baseline and in_scope(name) and protection(name))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--json', type=Path, help='write the complete reference inventory')
    args = parser.parse_args()
    frozen = subprocess.check_output(
        ['git', 'ls-tree', '-rz', '--name-only', HISTORY_BASELINE], cwd=REPO).decode().split('\0')
    frozen = set(frozen)
    result = check(REPO, git_paths(REPO), frozen)
    changed = changed_historical_files(REPO, HISTORY_BASELINE, frozen)
    result['changed_historical_files'] = changed
    rows = result['references']
    counts = Counter(row['category'] for row in rows)
    files = {row['file'] for row in rows if row['category'] != 'outside_scope'}
    failures = [row for row in rows if row['category'] in {'R1', 'R2'}]
    for row in failures:
        print('{file}:{line}: {category} {reason}: {target}'.format(**row))
    for name in changed:
        print(f'{name}: frozen baseline file modified or removed')
    print(f"reference audit: {result['tracked_files']} tracked files, {result['scanned_text_files']} text files, "
          f"{len(files)} MultiSIM files with references; " + json.dumps(dict(sorted(counts.items()))))
    exemptions = Counter(row['reason'] for row in rows if row['category'] in {'R5', 'R6'})
    print('historical references: ' + json.dumps(dict(sorted(exemptions.items()))))
    if args.json:
        args.json.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    return bool(failures or changed)


if __name__ == '__main__':
    sys.exit(main())
