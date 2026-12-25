"""Local repair fingerprints must not hide unrelated upstream drift."""
import hashlib
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

TEST = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(TEST / 'scripts'))
import check_upstream_sync as sync


class UpstreamRepairProvenance(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name)
        (self.root / 'docs').mkdir()
        self.source = self.root / 'source.cpp'
        self.source.write_bytes(b'repaired')
        self.patch = self.root / 'repair.patch'
        self.patch.write_bytes(b'explicit repair delta')
        sha = lambda value: hashlib.sha256(value).hexdigest()
        self.repair = dict(upstream_sha256=sha(b'upstream'), repaired_sha256=sha(b'repaired'),
                           patch='repair.patch', patch_sha256=sha(self.patch.read_bytes()))
        self.spec = dict(upstream='pinned', reference_sources={}, local_repairs={'source.cpp': self.repair})
        stream = io.BytesIO()
        with tarfile.open(fileobj=stream, mode='w') as archive:
            item = tarfile.TarInfo('source.cpp')
            item.size = len(b'upstream')
            archive.addfile(item, io.BytesIO(b'upstream'))
        self.archive = stream.getvalue()
        self.groups = None

    def check(self):
        (self.root / 'docs/Upstream_Sync_Test_Adaptation.json').write_text(json.dumps(self.spec))
        groups = self.groups
        if groups is None:
            groups = [{'files': sorted(set(self.spec['local_repairs']) | set(self.spec.get('local_additions', {})))}]
        (self.root / 'docs/Legacy_Behavior_Baseline.json').write_text(json.dumps({'groups': groups}))
        with patch.object(sync, 'TEST', self.root), patch.object(sync, 'CORE', self.root), \
                patch.object(sync.subprocess, 'check_output', return_value=self.archive):
            return sync.check()

    def test_known_repair_is_reported_separately(self):
        result = self.check()
        self.assertEqual(result['files'], [])
        self.assertEqual(result['local_repairs'], ['source.cpp'])

    def test_unlisted_source_drift_is_rejected(self):
        self.spec['local_repairs'] = {}
        with self.assertRaisesRegex(RuntimeError, 'Upstream file differs'):
            self.check()

    def test_repaired_source_drift_is_rejected(self):
        self.source.write_bytes(b'unrelated change')
        with self.assertRaisesRegex(RuntimeError, 'Local repair provenance differs'):
            self.check()

    def test_patch_drift_is_rejected(self):
        self.patch.write_bytes(b'changed patch')
        with self.assertRaisesRegex(RuntimeError, 'Local repair provenance differs'):
            self.check()

    def test_upstream_base_drift_is_rejected(self):
        self.repair['upstream_sha256'] = 'wrong'
        with self.assertRaisesRegex(RuntimeError, 'Local repair provenance differs'):
            self.check()

    def test_unknown_repair_path_is_rejected(self):
        self.source.write_bytes(b'upstream')
        self.spec['local_repairs'] = {'unknown.cpp': self.repair}
        with self.assertRaisesRegex(RuntimeError, 'does not name an upstream source'):
            self.check()

    def test_fingerprinted_addition_is_reported(self):
        (self.root / 'lifecycle.h').write_bytes(b'owned barrier')
        self.spec['local_additions'] = {'lifecycle.h': {'sha256': hashlib.sha256(b'owned barrier').hexdigest()}}
        self.assertEqual(self.check()['local_additions'], ['lifecycle.h'])

    def test_addition_drift_is_rejected(self):
        self.spec['local_additions'] = {'lifecycle.h': {'sha256': 'wrong'}}
        with self.assertRaisesRegex(RuntimeError, 'Local addition provenance differs'):
            self.check()

    def test_addition_cannot_override_upstream(self):
        self.spec['local_additions'] = {'source.cpp': {'sha256': hashlib.sha256(b'repaired').hexdigest()}}
        with self.assertRaisesRegex(RuntimeError, 'Local addition provenance differs'):
            self.check()

    def test_addition_cannot_escape_repository(self):
        self.spec['local_additions'] = {'../escape.h': {'sha256': 'wrong'}}
        with self.assertRaisesRegex(RuntimeError, 'Local addition provenance differs'):
            self.check()

    def test_behavior_baseline_classifies_every_repair(self):
        self.groups = [{'files': ['source.cpp']}]
        self.assertEqual(self.check()['local_repairs'], ['source.cpp'])

    def test_unclassified_or_duplicated_repair_is_rejected(self):
        for groups in ([], [{'files': ['source.cpp']}, {'files': ['source.cpp']}],
                       [{'files': ['source.cpp', 'unknown.cpp']}]):
            with self.subTest(groups=groups):
                self.groups = groups
                with self.assertRaisesRegex(RuntimeError, 'exactly one behavior baseline group'):
                    self.check()


class UpstreamObjects(unittest.TestCase):
    """The upstream commit belongs to another repository, so a clone of this one does not contain it."""

    def git(self, repo, *args, stdin=None):
        return subprocess.run(['git', '-C', str(repo), '-c', 'user.name=x', '-c', 'user.email=x@example.invalid', *args],
                              input=stdin, capture_output=True, check=True).stdout

    def test_clone_without_the_commit_reads_it_from_the_pack(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            origin, clone, test = root / 'origin', root / 'clone', root / 'test'
            (test / 'config').mkdir(parents=True)
            origin.mkdir()
            self.git(origin, 'init', '-q', '-b', 'main')
            for name, text in (('same.cpp', 'same'), ('repaired.cpp', 'upstream')):
                (origin / name).write_text(text)
            self.git(origin, 'add', '-A')
            tree = self.git(origin, 'write-tree').decode().strip()
            upstream = self.git(origin, 'commit-tree', '-m', 'upstream', tree).decode().strip()
            (origin / 'repaired.cpp').write_text('repaired')
            self.git(origin, 'add', '-A')
            self.git(origin, 'commit', '-q', '-m', 'main')
            self.git(root, 'clone', '-q', '--no-local', str(origin), str(clone))
            missing = [upstream, tree, self.git(origin, 'rev-parse', f'{tree}:repaired.cpp').decode().strip()]
            pack = self.git(origin, 'pack-objects', '-q', '--stdout', stdin='\n'.join(missing).encode())
            with patch.object(sync, 'REPO', clone), patch.object(sync, 'TEST', test):
                with self.assertRaisesRegex(RuntimeError, 'is not available'):
                    sync.upstream_archive(upstream)
                sync.pack_of(upstream).write_bytes(pack)
                with tarfile.open(fileobj=io.BytesIO(sync.upstream_archive(upstream))) as archive:
                    self.assertEqual({'same.cpp': b'same', 'repaired.cpp': b'upstream'},
                                     {entry.name: archive.extractfile(entry).read() for entry in archive if entry.isfile()})
                # Git names every object by its content, so other content cannot pose as the upstream commit.
                sync.pack_of(upstream).write_bytes(pack[:-30] + bytes(30))
                with self.assertRaisesRegex(RuntimeError, 'is damaged'):
                    sync.upstream_archive(upstream)
            self.assertEqual(b'', self.git(clone, 'status', '--porcelain'))
            self.assertNotEqual(0, subprocess.run(['git', '-C', str(clone), 'cat-file', '-e', upstream], capture_output=True).returncode)

    def test_stored_pack_completes_the_history_of_this_repository(self):
        """Everything of the upstream commit is either in the pack or part of the history that every clone has."""
        upstream = json.loads((TEST / 'docs/Upstream_Sync_Test_Adaptation.json').read_text())['upstream']
        with tempfile.TemporaryDirectory() as place:
            stored = sync.unpacked(upstream, Path(place))
            listed = subprocess.run(['git', 'verify-pack', '-v', str(stored)], capture_output=True, text=True, check=True).stdout
            packed = {line.split()[0] for line in listed.splitlines() if len(line.split()) > 1 and line.split()[1] in ('commit', 'tree', 'blob')}
            seen = dict(os.environ, GIT_ALTERNATE_OBJECT_DIRECTORIES=place)
            ask = lambda *args: subprocess.run(['git', '-C', str(sync.REPO), *args], capture_output=True, text=True, check=True, env=seen).stdout
            needed = {upstream, ask('rev-parse', upstream + '^{tree}').strip()}
            needed |= {line.split()[2] for line in ask('ls-tree', '-r', '-t', upstream).splitlines()}
        history = {line.split()[0] for line in self.git(sync.REPO, 'rev-list', '--objects', 'HEAD').decode().splitlines()}
        self.assertIn(upstream, packed)
        self.assertEqual(set(), needed - packed - history)


if __name__ == '__main__':
    unittest.main()
