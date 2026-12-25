#!/usr/bin/env python3
"""Verify exact upstream bytes and explicitly fingerprinted local repairs."""
import argparse
import hashlib
import io
import json
import os
import subprocess
import tarfile
import tempfile
from pathlib import Path
from _paths import CORE, REPO, TEST

def pack_of(commit):
    return TEST / f'config/upstream_{commit[:12]}.pack'


def unpacked(commit, place):
    """Makes the stored pack readable below an object folder and returns it, or None without a pack."""
    source = pack_of(commit)
    if not source.is_file():
        return None
    (place / 'pack').mkdir()
    copy = place / 'pack' / source.name
    copy.write_bytes(source.read_bytes())
    done = subprocess.run(['git', 'index-pack', str(copy)], cwd=REPO, capture_output=True, text=True)
    if done.returncode:
        raise RuntimeError(f'{source.name} is damaged: {done.stderr.strip()}')
    return copy


def upstream_archive(commit):
    """
    Returns the files of the upstream commit as a tar archive.

    The commit belongs to the upstream repository, so no clone of this one contains it. The pack holds only the objects
    that the history of main lacks. Git names objects by their content; a pack can complete the commit but not change it.
    """
    with tempfile.TemporaryDirectory() as directory:
        unpacked(commit, Path(directory))
        environment = dict(os.environ, GIT_ALTERNATE_OBJECT_DIRECTORIES=directory)
        try:
            return subprocess.check_output(['git', 'archive', commit], cwd=REPO, env=environment)
        except subprocess.CalledProcessError:
            raise RuntimeError(f'upstream commit {commit} is not available; {pack_of(commit).name} or a part of the '
                               'main history is missing') from None


def check():
    spec = json.loads((TEST / 'docs/Upstream_Sync_Test_Adaptation.json').read_text())
    for name, item in spec['reference_sources'].items():
        original = subprocess.check_output(['git', 'show', item['commit'] + ':' + item['source']], cwd=REPO)
        if hashlib.sha256(original).hexdigest() != item['sha256'] or (TEST / name).read_bytes() != original:
            raise RuntimeError('Test reference provenance differs: ' + name)
    raw = upstream_archive(spec['upstream'])
    upstream_paths = set()
    checked = []
    repairs = spec.get("local_repairs", {})
    verified_repairs = []
    with tarfile.open(fileobj=io.BytesIO(raw)) as archive:
        for entry in archive:
            if not entry.isfile() or entry.name == 'AGENTS.md' or entry.name.startswith('docs/'):
                continue
            upstream_paths.add(entry.name)
            expected = archive.extractfile(entry).read()
            path = CORE / entry.name
            repair = repairs.get(entry.name)
            if repair:
                patch = TEST / repair['patch']
                if (hashlib.sha256(expected).hexdigest() != repair['upstream_sha256'] or
                        not patch.is_file() or
                        hashlib.sha256(patch.read_bytes()).hexdigest() != repair['patch_sha256'] or
                        not path.is_file() or
                        hashlib.sha256(path.read_bytes()).hexdigest() != repair['repaired_sha256']):
                    raise RuntimeError('Local repair provenance differs: ' + entry.name)
                verified_repairs.append(entry.name)
                continue
            if not path.is_file() or path.read_bytes() != expected:
                raise RuntimeError('Upstream file differs: ' + entry.name)
            checked.append({'path': entry.name, 'sha256': hashlib.sha256(expected).hexdigest()})
    if set(verified_repairs) != set(repairs):
        raise RuntimeError('Local repair does not name an upstream source')
    additions = spec.get('local_additions', {})
    for name, item in additions.items():
        path = CORE / name
        if (name in upstream_paths or Path(name).is_absolute() or '..' in Path(name).parts or
                not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != item['sha256']):
            raise RuntimeError('Local addition provenance differs: ' + name)
    baseline = json.loads((TEST / 'docs/Legacy_Behavior_Baseline.json').read_text())
    classified = [name for group in baseline['groups'] for name in group['files']]
    if len(classified) != len(set(classified)) or set(classified) != set(repairs) | set(additions):
        raise RuntimeError('Every local repair and addition must belong to exactly one behavior baseline group')
    for name in ['include/legacy_sim_query_binding.h', 'src/legacy_sim_query_binding.cpp']:
        if (CORE / 'services/core' / name).exists():
            raise RuntimeError('Production binding remains: ' + name)
    return {'upstream': spec['upstream'], 'status': 'PASS', 'files': checked, 'local_repairs': verified_repairs, 'local_additions': sorted(additions),
            'excluded': ['AGENTS.md', 'docs/'], 'scope': 'exact upstream bytes except fingerprinted local repairs; additions fingerprinted separately; excludes local instructions and documentation'}
if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output')
    args = parser.parse_args()
    result = check()
    if args.output:
        from pathlib import Path
        Path(args.output).write_text(json.dumps(result, indent=2) + '\n')
    print('upstream sync: PASS (' + str(len(result['files'])) + ' exact files; ' + str(len(result['local_repairs'])) + ' fingerprinted local repairs; ' + result['upstream'] + ')')
