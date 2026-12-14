"""Verify the closed source-evolution history at the fixed team-development handoff baseline.

Before the handoff, every accepted Target change was replayed file by file from the live tree.
After the handoff, that replay runs only against the committed baseline snapshot, with the
baseline's own guard scripts. Live Target sources evolve under the structural rules in
check_structure.py; the historical evidence files stay byte-identical to the baseline.
"""
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile

MANIFEST = Path(__file__).with_name('handoff_baseline.json')
ARCHITECTURE = 'telephony_core_service/services/multisim/test/cases/architecture/'
# The replay and the protected set are fixed here as well as in the manifest, so shortening either
# in the manifest alone fails the gate instead of silently narrowing the historical protection.
REQUIRED_REPLAY = [[ARCHITECTURE + 'check_structure.py', '--migration'], [ARCHITECTURE + 'test_structure.py'],
                   [ARCHITECTURE + 'test_comment_evolution.py']]
REQUIRED_EVIDENCE = {ARCHITECTURE + name for name in (
    'source_migration.json', 'directory_migration_20261112.json', 'documentation_migration.json',
    'directory-gn-comparison.json', 'multisim_naming_governance_20261204_map.json', 'source_evolution.py',
    'check_directory_migration.py', 'comment_evolution.py', 'documentation_migration.py',
    'test_comment_evolution.py')}


def load_manifest(path=MANIFEST):
    manifest = json.loads(path.read_text())
    if manifest.get('schema_version') != 1 or len(manifest.get('commit', '')) != 40:
        raise ValueError('Handoff baseline manifest must name one full commit SHA')
    if manifest.get('replay') != REQUIRED_REPLAY:
        raise ValueError('Handoff baseline replay must run the fixed baseline guards')
    return manifest


def git(repo, *arguments, data=None):
    return subprocess.check_output(['git', *arguments], cwd=repo, input=data)


def verify_objects(repo, manifest):
    """Require the fixed commit and recorded trees, and keep the baseline in the checked history."""
    commit = manifest['commit']
    try:
        git(repo, 'cat-file', '-e', commit + '^{commit}')
    except subprocess.CalledProcessError as error:
        raise ValueError('Handoff baseline commit is not available: ' + commit) from error
    for path, tree in manifest['trees'].items():
        if git(repo, 'rev-parse', f'{commit}:{path}').decode().strip() != tree:
            raise ValueError('Handoff baseline tree differs: ' + path)
    if subprocess.run(['git', 'merge-base', '--is-ancestor', commit, 'HEAD'], cwd=repo).returncode:
        raise ValueError('Handoff baseline is not an ancestor of HEAD')
    baseline_names = git(repo, 'ls-tree', '-r', '--name-only', commit, '--', ARCHITECTURE).decode().split('\n')
    required = REQUIRED_EVIDENCE | {name for name in baseline_names if name.endswith('_source_evolution.json')}
    if not required <= set(manifest['frozen_evidence']):
        raise ValueError('Frozen evidence list omits baseline records: ' +
                         ', '.join(sorted(required - set(manifest['frozen_evidence']))))


def baseline_blobs(repo, commit, names):
    """Read every frozen evidence blob in one Git process."""
    raw = git(repo, 'cat-file', '--batch', data=''.join(f'{commit}:{name}\n' for name in names).encode())
    stream, blobs = io.BytesIO(raw), {}
    for name in names:
        header = stream.readline().split()
        if len(header) != 3 or header[1] != b'blob':
            raise ValueError('Historical evidence is missing from the handoff baseline: ' + name)
        blobs[name] = stream.read(int(header[2]))
        stream.read(1)
    return blobs


def verify_frozen_evidence(repo, manifest, read=None):
    """Historical manifests and replay scripts are evidence: the live copies may not drift."""
    names = manifest['frozen_evidence']
    if len(set(names)) != len(names) or not names:
        raise ValueError('Frozen historical evidence list must be non-empty and unique')
    read = read or (lambda name: (Path(repo) / name).read_bytes() if (Path(repo) / name).is_file() else None)
    for name, data in baseline_blobs(repo, manifest['commit'], names).items():
        if read(name) != data:
            raise ValueError('Historical evidence changed after the handoff baseline: ' + name)
    return len(names)


def materialize(repo, manifest, destination):
    archive = git(repo, 'archive', '--format=tar', manifest['commit'], '--', *manifest['snapshot']['include'],
                  *(':(exclude)' + path for path in manifest['snapshot']['exclude']))
    with tarfile.open(fileobj=io.BytesIO(archive)) as stream:
        stream.extractall(destination, filter='data')
    return Path(destination)


def replay(repo, manifest, output=None):
    """Run the baseline's own historical guards against the baseline bytes."""
    git_dir = git(repo, 'rev-parse', '--absolute-git-dir').decode().strip()
    environment = dict(os.environ, GIT_DIR=git_dir, PYTHONDONTWRITEBYTECODE='1')
    environment.pop('GIT_WORK_TREE', None)
    results = []
    with tempfile.TemporaryDirectory(prefix='multisim-handoff-history-') as temporary:
        root = materialize(repo, manifest, temporary)
        for command in manifest['replay']:
            script = root / command[0]
            completed = subprocess.run([sys.executable, '-B', str(script), *command[1:]], cwd=root,
                                       env=environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            results.append({'command': command, 'exit_code': completed.returncode})
            if output:
                Path(output).mkdir(parents=True, exist_ok=True)
                (Path(output) / (Path(command[0]).stem + '.log')).write_text(completed.stdout)
            if completed.returncode:
                tail = '\n'.join(completed.stdout.splitlines()[-20:])
                raise ValueError(f'Historical replay failed at the handoff baseline: {command[0]}\n{tail}')
    return results


def verify(repo, output=None, manifest_path=MANIFEST):
    manifest = load_manifest(manifest_path)
    verify_objects(repo, manifest)
    frozen = verify_frozen_evidence(repo, manifest)
    results = replay(repo, manifest, output)
    print(f"historical source evolution: PASS (closed at {manifest['commit'][:12]}; "
          f"{frozen} frozen evidence files; {len(results)} baseline guard runs)", flush=True)
    return {'commit': manifest['commit'], 'frozen_evidence': frozen, 'replay': results}


if __name__ == '__main__':
    import argparse
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'scripts'))
    from _paths import REPO
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, help='Keep replay logs here')
    arguments = parser.parse_args()
    try:
        verify(REPO, arguments.output)
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, 'historical source evolution: FAIL: ' + str(error) + '\n')
