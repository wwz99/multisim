#!/usr/bin/env python3
"""Collect framework/contract/CI/architecture technical tests using one protocol. Test files run side by side."""
import argparse
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from time import perf_counter

from _paths import REPO, TEST

SUITE = TEST / 'cases/internal/infrastructure'
# Files that take longer than all others together, with the number of parts that run side by side.
SPLIT = {'test_deliver.py': 8}
LIST = """import sys, unittest
def names(suite):
    for entry in suite:
        yield from names(entry) if isinstance(entry, unittest.TestSuite) else [entry.id()]
print(*names(unittest.defaultTestLoader.discover(*sys.argv[1:])), sep='\\n')"""


def exit_code(code, text):
    """Fails a file that ran no test; Python 3.11 and older report success for it."""
    return code or int('\nRan 0 tests' in text)


def commands_for(path):
    """Returns the commands that run every case of a test file exactly once, in several parts for a long file."""
    whole = [sys.executable, '-B', '-m', 'unittest', 'discover', '-s', str(SUITE), '-p', path.name, '-v']
    if path.name not in SPLIT:
        return [whole]
    listed = subprocess.run([sys.executable, '-B', '-c', LIST, str(SUITE), path.name], cwd=REPO, capture_output=True, text=True)
    cases = listed.stdout.split()
    # A file that cannot be loaded or has no case runs whole, so that the usual error is reported.
    if listed.returncode or not cases or not all(name.startswith(path.stem + '.') for name in cases):
        return [whole]
    parts = [cases[start::SPLIT[path.name]] for start in range(SPLIT[path.name])]
    return [[sys.executable, '-B', '-m', 'unittest', '-v', *part] for part in parts if part]


def main():
    """Runs every test file in its own process and fails when one of them fails or runs no test."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--only', nargs='+', metavar='FILE', help='Run only these files, named without .py')
    args = parser.parse_args()
    output = args.output
    files = sorted(SUITE.glob('test_*.py'))
    unknown = set(args.only or []) - {path.stem for path in files}
    if unknown:
        parser.error('no such test file: ' + ', '.join(sorted(unknown)))
    output.mkdir(parents=True, exist_ok=True)
    files = [path for path in files if not args.only or path.stem in args.only]
    # The long files start first, so that no worker waits for them at the end.
    files.sort(key=lambda path: path.name not in SPLIT)
    commands = [(path.name, command) for path in files for command in commands_for(path)]
    if not args.only:
        tables = TEST / 'cases/architecture/test_g2a_source_tables.py'
        commands.append((tables.name, [sys.executable, '-B', str(tables), '-v']))

    def run(entry):
        index, (name, command) = entry
        log = output / f'{index}.log'
        profile = str(output / f'technical-{index}-%p.profraw')
        started = perf_counter()
        # A caller that records the files read by every process hands its module down on the same path.
        modules = os.pathsep.join(filter(None, [str(SUITE), os.environ.get('PYTHONPATH')]))
        with log.open('w') as stream:
            code = subprocess.run(command, cwd=REPO, stdout=stream, stderr=subprocess.STDOUT,
                                  env=dict(os.environ, LLVM_PROFILE_FILE=profile, PYTHONPATH=modules)).returncode
        code = exit_code(code, log.read_text(errors='replace'))
        return {'file': name, 'command': command, 'exit_code': code, 'status': 'FAIL' if code else 'PASS', 'log': log.name,
                'seconds': perf_counter() - started}

    with ThreadPoolExecutor(min(os.cpu_count() or 1, 6)) as pool:
        rows = list(pool.map(run, enumerate(commands)))
    failed = [row for row in rows if row['exit_code']]
    for row in failed:
        print(f"{row['file']}: FAIL, {output / row['log']}")
    (output / 'result.json').write_text(json.dumps({'commands': rows, 'status': 'FAIL' if failed else 'PASS'}, indent=2) + '\n')
    print(f"Report: {output / 'result.json'}", flush=True)
    return 1 if failed else 0


if __name__ == '__main__':
    raise SystemExit(main())
