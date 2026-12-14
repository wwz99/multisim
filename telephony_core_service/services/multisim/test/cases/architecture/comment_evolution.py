"""Verify approved C++ comment-only source evolution with exact Git ancestry."""

from io import BytesIO
import hashlib
from pathlib import Path
import subprocess


MANIFEST_NAME = "multisim_comment_enrichment_20261207_source_evolution.json"
SOURCE_PREFIX = "telephony_core_service/services/multisim"
ALGORITHM = "cpp-effective-tokens-v1"

OPERATORS = tuple(
    token.encode()
    for token in sorted(
        (
            "...", ">>=", "<<=", "->*", "<=>", "::", "->", "++", "--", "<=",
            ">=", "==", "!=", "&&", "||", "<<", ">>", "+=", "-=", "*=", "/=",
            "%=", "&=", "|=", "^=", "##", ".*",
        ),
        key=len,
        reverse=True,
    )
)


def splice_lines(source):
    result = bytearray()
    index = 0
    while index < len(source):
        if source.startswith(b"\\\r\n", index):
            index += 3
        elif source.startswith(b"\\\n", index):
            index += 2
        else:
            result.append(source[index])
            index += 1
    return bytes(result)


def raw_literal_end(source, index):
    prefix_length = 0
    for prefix in (b'u8R"', b'uR"', b'UR"', b'LR"', b'R"'):
        if source.startswith(prefix, index):
            prefix_length = len(prefix)
            break
    if prefix_length == 0:
        return None
    cursor = index + prefix_length
    delimiter = bytearray()
    while cursor < len(source) and source[cursor] != ord("("):
        value = source[cursor]
        if value in b" ()\\\t\r\n" or len(delimiter) >= 16:
            return None
        delimiter.append(value)
        cursor += 1
    if cursor >= len(source):
        return None
    terminator = b")" + bytes(delimiter) + b'"'
    end = source.find(terminator, cursor + 1)
    return None if end < 0 else end + len(terminator)


def literal_end(source, index):
    quote_index = index
    for prefix in (b"u8", b"u", b"U", b"L"):
        if source.startswith(prefix, index) and index + len(prefix) < len(source):
            if source[index + len(prefix)] in b"'\"":
                quote_index = index + len(prefix)
                break
    if quote_index >= len(source) or source[quote_index] not in b"'\"":
        return None
    quote = source[quote_index]
    cursor = quote_index + 1
    while cursor < len(source):
        if source[cursor] == ord("\\"):
            cursor += 2
        elif source[cursor] == quote:
            return cursor + 1
        else:
            cursor += 1
    raise ValueError("Unterminated C++ string or character literal")


def number_end(source, index):
    if not (source[index : index + 1].isdigit() or
            source[index : index + 1] == b"." and index + 1 < len(source) and
            source[index + 1 : index + 2].isdigit()):
        return None
    cursor = index
    while cursor < len(source):
        value = source[cursor]
        if chr(value).isalnum() or value in b"_'.":
            cursor += 1
        elif value in b"+-" and cursor > index and source[cursor - 1 : cursor] in (b"e", b"E", b"p", b"P"):
            cursor += 1
        else:
            break
    return cursor


def identifier_end(source, index):
    if not (chr(source[index]).isalpha() or source[index] in b"_$" or source[index] >= 128):
        return None
    cursor = index + 1
    while cursor < len(source):
        if chr(source[cursor]).isalnum() or source[cursor] in b"_$" or source[cursor] >= 128:
            cursor += 1
        else:
            break
    return cursor


def cpp_effective_tokens(source):
    source = splice_lines(source)
    tokens = []
    line = 1
    line_has_token = False
    separated = True
    index = 0
    while index < len(source):
        value = source[index]
        if value in b" \t\f\v\r":
            separated = True
            index += 1
            continue
        if value == ord("\n"):
            line += 1
            line_has_token = False
            separated = True
            index += 1
            continue
        if source.startswith(b"//", index):
            end = source.find(b"\n", index + 2)
            index = len(source) if end < 0 else end
            separated = True
            continue
        if source.startswith(b"/*", index):
            end = source.find(b"*/", index + 2)
            if end < 0:
                raise ValueError("Unterminated C++ block comment")
            line += source.count(b"\n", index, end + 2)
            index = end + 2
            separated = True
            continue

        end = raw_literal_end(source, index)
        if end is None:
            end = literal_end(source, index)
        if end is None:
            end = number_end(source, index)
        if end is None:
            end = identifier_end(source, index)
        if end is not None:
            token = source[index:end]
        else:
            token = next((operator for operator in OPERATORS if source.startswith(operator, index)), None)
            if token is None:
                token = source[index:index + 1]
                end = index + 1
            else:
                end = index + len(token)
        tokens.append((token, line, separated, not line_has_token))
        line_has_token = True
        separated = False
        index = end

    effective = [token for token, _, _, _ in tokens]
    directives = []
    for position, (token, line_number, gap, first) in enumerate(tokens):
        if token != b"#" or not first:
            continue
        end = position + 1
        while end < len(tokens) and tokens[end][1] == line_number:
            end += 1
        directives.append(tuple((entry[0], entry[2]) for entry in tokens[position:end]))
    line_macros = tuple(line_number for token, line_number, _, _ in tokens if token == b"__LINE__")
    return tuple(effective), tuple(directives), line_macros


def cpp_effective_fingerprint(source):
    digest = hashlib.sha256()
    tokens, directives, line_macros = cpp_effective_tokens(source)
    for group, values in ((b"T", tokens), (b"D", directives), (b"L", line_macros)):
        digest.update(group)
        for value in values:
            if isinstance(value, tuple):
                encoded = b"".join(
                    len(item).to_bytes(4, "big") + item
                    for pair in value
                    for item in (pair[0], b"1" if pair[1] else b"0")
                ) if value and isinstance(value[0], tuple) else str(value).encode()
            elif isinstance(value, int):
                encoded = str(value).encode()
            else:
                encoded = value
            digest.update(len(encoded).to_bytes(8, "big"))
            digest.update(encoded)
    return digest.hexdigest()


def require_cpp_equivalent(before, after, name):
    if cpp_effective_tokens(before) != cpp_effective_tokens(after):
        raise ValueError("C++ effective tokens changed: " + name)


def committed_blobs(repo, revision, names):
    specs = [revision + ":" + SOURCE_PREFIX + "/" + name for name in names]
    raw = subprocess.check_output(
        ["git", "cat-file", "--batch"],
        input=("\n".join(specs) + "\n").encode(),
        cwd=repo,
    )
    stream = BytesIO(raw)
    result = {}
    for name in names:
        header = stream.readline().decode().split()
        if len(header) != 3 or header[1] != "blob":
            raise ValueError("Missing committed comment-evolution input: " + name)
        result[name] = stream.read(int(header[2]))
        if stream.read(1) != b"\n":
            raise ValueError("Malformed comment-evolution git blob response: " + name)
    return result


def parse_cpp_status_rows(rows):
    result = set()
    for row in rows:
        fields = row.split("\t")
        paths = fields[1:]
        cpp_paths = [name[len(SOURCE_PREFIX) + 1:] for name in paths
                     if name.startswith(SOURCE_PREFIX + "/") and Path(name).suffix in {".h", ".cpp"}]
        if not cpp_paths:
            continue
        if fields[0] != "M":
            raise ValueError("Comment evolution C++ diff contains non-modification status: " + row)
        result.update(cpp_paths)
    return result


def modified_cpp_paths(repo, baseline, commit):
    rows = subprocess.check_output(
        ["git", "diff", "--name-status", "--diff-filter=ACMRTD", baseline, commit, "--", SOURCE_PREFIX],
        cwd=repo,
        text=True,
    ).splitlines()
    return parse_cpp_status_rows(rows)


def load_manifest(directory):
    import json
    return json.loads((Path(directory) / MANIFEST_NAME).read_text())


def validate_manifest(repo, manifest):
    if manifest.get("kind") != "comment_only_cpp" or manifest.get("token_algorithm") != ALGORITHM:
        raise ValueError("Unsupported comment evolution manifest")
    baseline = manifest.get("baseline")
    commit = manifest.get("commit")
    if not baseline or not commit:
        raise ValueError("Comment evolution manifest requires baseline and commit")
    parent = subprocess.check_output(["git", "rev-parse", commit + "^"], cwd=repo, text=True).strip()
    if parent != baseline:
        raise ValueError("Comment evolution baseline is not the approved predecessor")

    files = manifest.get("files")
    predecessors = manifest.get("predecessor_files")
    fingerprints = manifest.get("token_fingerprints")
    if not isinstance(files, dict) or not files or not (set(files) == set(predecessors) == set(fingerprints)):
        raise ValueError("Comment evolution manifest file maps differ")
    if any(Path(name).suffix not in {".h", ".cpp"} for name in files):
        raise ValueError("Comment evolution manifest contains a non-C++ source")

    changed = modified_cpp_paths(repo, baseline, commit)
    if set(files) != changed:
        raise ValueError("Comment evolution manifest does not exactly match the committed C++ diff")

    names = sorted(files)
    before = committed_blobs(repo, baseline, names)
    after = committed_blobs(repo, commit, names)
    for name in names:
        if hashlib.sha256(before[name]).hexdigest() != predecessors[name]:
            raise ValueError("Comment evolution predecessor digest differs: " + name)
        if hashlib.sha256(after[name]).hexdigest() != files[name]:
            raise ValueError("Comment evolution approved digest differs: " + name)
        fingerprint = cpp_effective_fingerprint(before[name])
        if fingerprint != fingerprints[name] or fingerprint != cpp_effective_fingerprint(after[name]):
            raise ValueError("Comment evolution token evidence differs: " + name)
        require_cpp_equivalent(before[name], after[name], name)
    return before, after


def verify_current_source(source, manifest, skip=frozenset()):
    after = manifest["files"]
    for name, expected in after.items():
        if name in skip:
            continue
        path = source / name
        if not path.exists():
            if name.startswith("test/") and not (source / "test").exists():
                continue
            raise ValueError("Missing approved comment evolution source: " + name)
        if hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            raise ValueError("Comment enrichment 20261207 source input differs: " + name)
