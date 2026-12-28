#!/usr/bin/env python3
"""
Compares two runs of the checks result by result, for example before and after a change of the build or of the runner.

  compare_runs.py --old REPORT [REPORT ...] --new REPORT [REPORT ...]

A report is the result.json of a test.py session. A complete run may be split over several sessions: name them all. The
runs agree when both executed the same cases on the same backends with the same result, the same execution audits found
the same methods executed, and every other named check ended alike. Exit code 1 lists each difference.
"""
import argparse
import json
from pathlib import Path


def load(path):
    return json.loads(Path(path).read_text(encoding='utf-8'))


def outcomes(reports):
    """Returns {name: outcome} of every case, audited method, controlled defect and check of the given sessions."""
    found = {}

    def add(name, value):
        if found.setdefault(name, value) != value:
            raise ValueError(f'{name} has two results in one run: {found[name]} and {value}')

    for path in map(Path, reports):
        report = load(path)
        if report.get('status') is None or 'finished_utc' not in report:
            raise ValueError(f'{path} is not a finished report')
        for backend, rows in (report.get('backend_reports') or {}).items():
            for row in rows['cases']:
                add(f"case {backend} {row['target']} {row['id']}", row['status'])
        for row in report.get('commands') or []:
            add(f"check {row['name']}", row['status'])
        for audit in sorted(path.parent.glob('*/execution.json')):
            for row in load(audit)['methods']:
                add(f"audit {audit.parent.name} {row['owner']}.{row['method']}", (row['status'], tuple(
                    name.split('/telephony_core_service/')[-1] for name in row['files'])))
        for name in ('mutation', 'behavior-mutate', 'behavior-replay'):
            result = path.parent / name / 'result.json'
            data = load(result) if result.is_file() else {}
            for row in data.get('results') or []:
                add(f"defect {row['id']}", row['status'])
            # mutations.py lists the commands that build, detect and recover its fixed defects.
            for row in data.get('commands') or []:
                add(f"defect {row['name']}", 'as expected' if row['exit_code'] == row['expected_exit_code'] else 'unexpected')
    return found


def differences(old, new, ignored=()):
    """Lists every name whose outcome is missing on one side or differs."""
    names = sorted(name for name in {*old, *new} if name.removeprefix('check ') not in ignored)
    return [f"{name}: {old.get(name, 'absent')} -> {new.get(name, 'absent')}" for name in names if old.get(name) != new.get(name)]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--old', nargs='+', required=True, type=Path)
    parser.add_argument('--new', nargs='+', required=True, type=Path)
    parser.add_argument('--ignore-check', nargs='*', default=[], metavar='NAME',
                        help='Named checks that only one side ran on purpose; they are listed in the output')
    args = parser.parse_args()
    old, new = outcomes(args.old), outcomes(args.new)
    found = differences(old, new, args.ignore_check)
    print(*found, sep='\n', end='\n' if found else '')
    count = lambda side, kind: sum(name.startswith(kind + ' ') for name in side)
    for kind in ('case', 'audit', 'defect', 'check'):
        print(f'{kind}: {count(old, kind)} old, {count(new, kind)} new')
    for name in args.ignore_check:
        print(f'not compared: {name}')
    print(f'{len(found)} differences')
    return 1 if found or not count(old, 'case') + count(old, 'defect') else 0


if __name__ == '__main__':
    raise SystemExit(main())
