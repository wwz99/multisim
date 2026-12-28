#!/usr/bin/env python3
"""
Proves that the behavior scenarios detect wrong code.

replay  builds a recorded commit with a known defect and runs the normal dual comparison on it.
mutate  applies one production change at a time to a private copy of the current tree.

Both commands work in private checkouts below --out. They never write to this checkout,
its index or its branches. A build failure, crash or missing report is an engineering
error and is never counted as a detected defect.

Exit codes: 0 every defect detected, 1 a defect was missed, 2 the proof could not be completed.
"""
import argparse
import fcntl
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from time import perf_counter

from _paths import CORE, REPO, TEST
from behavior_evidence import proof_content

DEFECTS = TEST / 'config/historical_defects.json'
VARIANTS = TEST / 'config/behavior_mutations.json'
TEST_PATH = TEST.relative_to(REPO)
CORE_PATH = CORE.relative_to(REPO)
DEPENDENCIES = ('gtest_root', 'openssl_root', 'runtime_root', 'dependency_config')


class EngineeringError(RuntimeError):
    """The environment or the test project failed, so nothing is known about the defect."""


def git(*args, cwd=REPO, **kwargs):
    return subprocess.check_output(['git', *args], cwd=cwd, **kwargs)


def has_commit(commit):
    return subprocess.run(['git', 'cat-file', '-e', commit + '^{commit}'], cwd=REPO,
                          stderr=subprocess.DEVNULL).returncode == 0


def put(path, data):
    """Writes only changed content, so an incremental build keeps its objects."""
    if not path.is_file() or path.is_symlink() or path.read_bytes() != data:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)


def changed_paths(tree):
    names = git('status', '--porcelain', '-z', '--untracked-files=all', '--no-renames', cwd=tree)
    return [os.fsdecode(row[3:]) for row in names.split(b'\0') if row]


def checkout(tree, commit, overlay):
    """
    Restores a private checkout of one commit and applies exactly the given files.

    overlay maps repository paths to bytes, or to None for a file that must be absent.
    """
    if not (tree / '.git').is_dir():
        shutil.rmtree(tree, ignore_errors=True)
        tree.parent.mkdir(parents=True, exist_ok=True)
        git('clone', '--quiet', '--shared', '--no-checkout', str(REPO), str(tree))
    if git('rev-parse', '--verify', '--quiet', 'HEAD', cwd=tree, text=True).strip() != commit or \
            not (tree / CORE_PATH).is_dir():
        git('checkout', '--quiet', '--force', '--detach', commit, cwd=tree)
    for name in changed_paths(tree):
        if name not in overlay:
            restore(tree, name)
    for name, data in overlay.items():
        if data is None:
            (tree / name).unlink(missing_ok=True)
        else:
            put(tree / name, data)


def restore(tree, name):
    """Returns one file of a private checkout to its committed content."""
    committed = subprocess.run(['git', 'show', 'HEAD:' + name], cwd=tree, capture_output=True)
    if committed.returncode:
        (tree / name).unlink(missing_ok=True)
    else:
        put(tree / name, committed.stdout)


def files_below(name):
    path = TEST / name
    found = [path] if path.is_file() else sorted(item for item in path.rglob('*') if item.is_file())
    if not found:
        raise EngineeringError(f'Missing overlay path: {name}')
    return {(TEST_PATH / item.relative_to(TEST)).as_posix(): item.read_bytes()
            for item in found if '__pycache__' not in item.parts}


def working_changes():
    """Copies uncommitted work, so the proof covers the code that is being reviewed."""
    return {name: (REPO / name).read_bytes() if (REPO / name).is_file() else None for name in changed_paths(REPO)
            if name.startswith(CORE_PATH.as_posix() + '/')}


def run_tests(tree, build, output, args, options):
    """Runs the normal test entry of a private checkout and returns its report."""
    output.mkdir(parents=True, exist_ok=True)
    for script in ('update_case_sources.py',):
        subprocess.run([sys.executable, '-B', str(tree / TEST_PATH / 'scripts' / script)], check=True)
    command = [sys.executable, '-B', str(tree / TEST_PATH / 'scripts/test.py'), 'run', *options,
               '--out', str(build), '--output', str(output), '--jobs', args.jobs]
    for name in DEPENDENCIES:
        if getattr(args, name):
            command += ['--' + name.replace('_', '-'), str(Path(getattr(args, name)).expanduser().resolve())]
    before = set(output.glob('sim-*'))
    with (output / 'test.log').open('a') as log:
        code = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT,
                              env={key: value for key, value in os.environ.items()
                                   if not key.startswith('SIM_BEHAVIOR_')}).returncode
    sessions = sorted(set(output.glob('sim-*')) - before)
    if len(sessions) != 1 or not (sessions[0] / 'result.json').is_file():
        raise EngineeringError(f'The test entry produced no report; see {output / "test.log"}')
    report = json.loads((sessions[0] / 'result.json').read_text())
    built = next((row for row in report['commands'] if row['name'] == 'host-build'), None)
    if not built or built['status'] != 'PASS':
        raise EngineeringError(f'Host build failed; see {sessions[0] / "host-build.log"}')
    return command, code, report, sessions[0]


def executed(report, name):
    """Returns a case that ran to a regular end, whatever its assertions decided."""
    case = next((row for row in report['cases'] if row['id'] == name), None)
    if not case:
        raise EngineeringError(f'{name} was not executed')
    if case['status'] not in ('PASS', 'FAIL') or case.get('unsafe_runtime') or not case.get('valid_xml'):
        raise EngineeringError(f'{name} did not end regularly: {case["status"]}')
    return case


def business_failure(case, marker):
    """Returns the first failed business assertion that contains the expected marker."""
    if case['status'] != 'FAIL' or case['details'].get('gtest') != 'FAIL':
        return None
    return next((text for text in case['details'].get('failures', []) if marker in text), None)


def capability_overlay(defects, bindings):
    """Connects the recorded bindings to their scenarios in the private registry only."""
    registry = json.loads((TEST / 'config/backend_capabilities.json').read_text())
    rows = {row['id']: row for row in registry['scenarios']}
    for defect in defects:
        row = rows.get(defect['scenario'])
        if not row:
            raise EngineeringError(f"{defect['id']}: scenario {defect['scenario']} is not registered")
        row.update(differential='SUPPORTED', target={
            'test': defect['target_case'], 'host': 'SUPPORTED', 'device': 'BLOCKED',
            'reason': 'Recorded Target of an isolated checkout.'})
        checks = row.get('collection_checks', {}).get('target')
        if checks:
            # The checks stay switched on and read the binding that runs instead of the current driver.
            case = 'TEST({}, {})'.format(*defect['target_case'].split('.'))
            checks['driver'] = next(Path(target).relative_to('cases').as_posix() for name, target in bindings.items()
                                    if case in (TEST / name).read_text())
    return (json.dumps(registry, indent=2) + '\n').encode()


def ledger_overlay(defects):
    """Names the recorded Target entries in the private ledger, so that the diagnosis points at the real code."""
    ledger = json.loads((CORE / 'docs/SIM_Migration_Tasks.json').read_text())
    entries = {row['scenario']: row['target_entry'] for row in reversed(defects)}
    for fact in ledger['behavior_facts'].values():
        for row in fact.get('compatibility_evidence', []):
            row['target_entry'] = entries.get(row['scenario_id'], row['target_entry'])
    return (json.dumps(ledger, ensure_ascii=False, indent=2) + '\n').encode()


def judge_defect(defect, report):
    """Decides from executed rows whether the recorded defect is visible."""
    legacy = executed(report, defect['legacy_case'])
    executed(report, defect['target_case'])
    if legacy['status'] != 'PASS':
        raise EngineeringError(f"{defect['legacy_case']} left the recorded Legacy behavior")
    differential = report.get('differential') or {}
    rows = differential.get('differences', []) + differential.get('open_differences', [])
    broken = [row for row in rows if 'row' not in row or row.get('reason')]
    if broken:
        raise EngineeringError(f'The two backends did not run the same scenario: {broken[0]}')
    found = {row['row']: row for row in rows}
    missing = [name for name in defect['differing_rows'] if name not in found]
    unexpected = [name for name in defect.get('matching_rows', []) if name in found]
    open_rows = {row['row'] for row in differential.get('open_differences', [])}
    first = min((found[name] for name in defect['differing_rows'] if name in found),
                key=lambda row: row['row_index'], default=None)
    detected = not missing and not unexpected
    status = 'NOT_DETECTED'
    if detected:
        status = 'OPEN_DIFFERENCE_DETECTED' if defect.get('unsettled') else 'DETECTED'
        if bool(defect.get('unsettled')) != bool(set(defect['differing_rows']) & open_rows):
            raise EngineeringError(f"{defect['id']}: the manifest and the rows disagree on what is settled")
    return {'status': status, 'differing_row_count': len(rows), 'missing_rows': missing,
            'rows_that_should_match': unexpected, 'first_difference': first,
            'evidence_rows': [found[name] for name in defect['differing_rows'] if name in found]}


def replay(args, work, output):
    manifest = json.loads(DEFECTS.read_text())
    selected = [row for row in manifest['defects'] if not args.only or row['id'] in args.only]
    results = []
    for commit in dict.fromkeys(row['commit'] for row in selected):
        defects = [row for row in selected if row['commit'] == commit]
        if not has_commit(commit):
            results += [{'id': row['id'], 'commit': commit, 'status': 'ENVIRONMENT_MISSING',
                         'reason': f'Commit is not available. Run: git fetch origin {manifest["source_ref"]}'}
                        for row in defects]
            continue
        overlay = {}
        for name in manifest['overlay']:
            overlay.update(files_below(name))
        for source, destination in manifest['bindings'].items():
            overlay[(TEST_PATH / destination).as_posix()] = (TEST / source).read_bytes()
        overlay[(TEST_PATH / 'config/backend_capabilities.json').as_posix()] = \
            capability_overlay(defects, manifest['bindings'])
        overlay[(CORE_PATH / 'docs/SIM_Migration_Tasks.json').as_posix()] = ledger_overlay(defects)
        tree = work / ('replay-' + commit[:12])
        checkout(tree / 'tree', commit, overlay)
        for scenario in dict.fromkeys(row['scenario'] for row in defects):
            rows = [row for row in defects if row['scenario'] == scenario]
            try:
                command, code, report, session = run_tests(
                    tree / 'tree', tree / 'build', output / scenario, args,
                    ['--backend', 'both', '--filter', scenario, '--target', rows[0]['legacy_target'],
                     'sim_test_target_host'])
            except (EngineeringError, subprocess.SubprocessError) as error:
                results += [{'id': row['id'], 'commit': commit, 'status': 'TEST_ENGINEERING_ERROR',
                             'reason': str(error)} for row in rows]
                continue
            for row in rows:
                base = {'id': row['id'], 'findings': row['findings'], 'task': row['task'], 'scenario': scenario,
                        'commit': commit, 'legacy_case': row['legacy_case'], 'target_case': row['target_case'],
                        'target_entry': row['target_entry'], 'unsettled': row.get('unsettled'),
                        'command': command, 'exit_code': code, 'report': str(session / 'result.json')}
                try:
                    name, _, symbol = row['target_entry'].partition('#')
                    source = tree / 'tree' / CORE_PATH / name
                    if not source.is_file() or symbol.rpartition('::')[2] not in source.read_text():
                        raise EngineeringError(f"{row['target_entry']} is not part of the recorded commit")
                    base.update(judge_defect(row, report), diagnosis=str(session / 'diagnosis.json'),
                                proves=proof_content('historical_defects', row))
                except EngineeringError as error:
                    base.update(status='TEST_ENGINEERING_ERROR', reason=str(error))
                results.append(base)
    return results


def mutate(args, work, output):
    manifest = json.loads(VARIANTS.read_text())
    selected = [row for row in manifest['variants'] if not args.only or row['id'] in args.only]
    tree, build = work / 'mutation/tree', work / 'mutation/build'
    head = git('rev-parse', 'HEAD', text=True).strip()
    changes = working_changes()
    checkout(tree, head, changes)

    def run(rows, label):
        targets = list(dict.fromkeys(row['target'] for row in rows))
        backends = {row['backend'] for row in rows}
        return run_tests(tree, build, output / label, args, [
            '--backend', backends.pop() if len(backends) == 1 else 'both', '--full-evidence',
            '--filter', ':'.join(dict.fromkeys(row['case'] for row in rows)), '--target', *targets])

    results = []
    groups = [[row for row in selected if row['backend'] == backend] for backend in ('legacy', 'target')]
    try:
        before = {}
        for group in filter(None, groups):
            _, _, report, session = run(group, 'before-' + group[0]['backend'])
            before[group[0]['backend']] = str(session / 'result.json')
            for row in group:
                if executed(report, row['case'])['status'] != 'PASS':
                    raise EngineeringError(f"{row['case']} fails before any variant is applied")
        for row in selected:
            result = {key: row[key] for key in ('id', 'risk', 'file', 'case', 'expected_failure', 'guards')}
            result.update(backend=row['backend'], proves=proof_content('mutations', row),
                          baseline_report=before[row['backend']])
            path = tree / CORE_PATH / row['file']
            original = path.read_bytes()
            text = original.decode()
            started = perf_counter()
            try:
                if text.count(row['original']) != 1:
                    raise EngineeringError(f"{row['id']}: the changed code must occur exactly once in {row['file']}")
                path.write_text(text.replace(row['original'], row['variant']))
                command, code, report, session = run([row], row['id'])
                case = executed(report, row['case'])
                failure = business_failure(case, row['expected_failure'])
                result.update(status='DETECTED' if failure else 'NOT_DETECTED', command=command, exit_code=code,
                              case_status=case['status'], failure=failure and failure[:1200],
                              report=str(session / 'result.json'))
            except (EngineeringError, subprocess.SubprocessError) as error:
                result.update(status='TEST_ENGINEERING_ERROR', reason=str(error))
            finally:
                path.write_bytes(original)
                result['seconds'] = round(perf_counter() - started, 1)
            results.append(result)
        for group in filter(None, groups):
            _, _, report, session = run(group, 'recovery-' + group[0]['backend'])
            for row in group:
                recovered = executed(report, row['case'])['status'] == 'PASS'
                result = next(item for item in results if item['id'] == row['id'])
                result.update(recovered=recovered, recovery_report=str(session / 'result.json'))
                if not recovered:
                    result.update(status='TEST_ENGINEERING_ERROR', reason='The case fails after the variant is removed')
    except (EngineeringError, subprocess.SubprocessError) as error:
        done = {row['id'] for row in results}
        results += [{'id': row['id'], 'status': 'TEST_ENGINEERING_ERROR', 'reason': str(error)}
                    for row in selected if row['id'] not in done]
    return results


def overall(results):
    states = {row['status'] for row in results}
    if 'NOT_DETECTED' in states:
        return 'FAIL', 1
    if not results or states - {'DETECTED', 'OPEN_DIFFERENCE_DETECTED'}:
        return 'BLOCKED', 2
    return 'PASS', 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('action', choices=['replay', 'mutate'])
    parser.add_argument('--out', type=Path, required=True, help='Build directory shared with the test entry')
    parser.add_argument('--output', type=Path, required=True, help='Directory for this report')
    parser.add_argument('--only', action='append', metavar='ID', help='Run one defect or variant; repeat for several')
    parser.add_argument('--jobs', default='3')
    for name in DEPENDENCIES:
        parser.add_argument('--' + name.replace('_', '-'))
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    work = args.out.resolve() / 'behavior-guardrail'
    work.mkdir(parents=True, exist_ok=True)
    if not any(getattr(args, name) for name in DEPENDENCIES) and (args.out / 'replacement.json').is_file():
        # The private checkouts use the dependencies that the last build below --out was verified with.
        args.dependency_config = args.out / 'replacement.json'
    known = json.loads((DEFECTS if args.action == 'replay' else VARIANTS).read_text())
    names = {row['id'] for row in known['defects' if args.action == 'replay' else 'variants']}
    if set(args.only or ()) - names:
        parser.error(f'Unknown ID: {sorted(set(args.only) - names)}')
    with (work / '.lock').open('a') as lock:
        fcntl.flock(lock.fileno(), fcntl.LOCK_EX)
        with tempfile.TemporaryDirectory(prefix='sim-behavior-') as scratch:
            # Reports keep logs of a run even when the destination is inside the source tree.
            results = (replay if args.action == 'replay' else mutate)(args, work, Path(scratch) / 'runs')
            shutil.copytree(Path(scratch) / 'runs', output / 'runs', dirs_exist_ok=True,
                            ignore=shutil.ignore_patterns('*.profraw'))
        text = json.dumps(results, ensure_ascii=False).replace(str(Path(scratch) / 'runs'), str(output / 'runs'))
        results = json.loads(text)
    status, code = overall(results)
    report = {'format': 'behavior_guardrail/1', 'action': args.action, 'status': status,
              'head': git('rev-parse', 'HEAD', text=True).strip(), 'uncommitted_files': sorted(changed_paths(REPO)),
              'results': results}
    (output / 'result.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n')
    for row in results:
        print(f"{row['status']}: {row['id']}" + (f" ({row['reason']})" if row.get('reason') else ''))
    print(f'Behavior guardrail {args.action}: {status}; report {output / "result.json"}')
    return code


if __name__ == '__main__':
    raise SystemExit(main())
