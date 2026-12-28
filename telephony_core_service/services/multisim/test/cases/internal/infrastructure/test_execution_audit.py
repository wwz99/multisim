"""The execution audits of one run share its coverage export; what each slice requires does not change."""
import contextlib
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

TEST = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(TEST / 'scripts'))
import audit_replacement_execution as audit

MERGE = """#!/usr/bin/env python3
import pathlib, sys
open(sys.argv[0] + '.calls', 'a').write('x')
pathlib.Path(sys.argv[-1]).write_text(' '.join(pathlib.Path(name).read_text() for name in sys.argv[3:-2]))
"""
EXPORT = """#!/usr/bin/env python3
import json, os, pathlib, sys
open(sys.argv[0] + '.calls', 'a').write('x')
if os.environ.get('EXPORT_FAILS'):
    raise SystemExit(1)
executed = pathlib.Path(sys.argv[3].split('=', 1)[1]).read_text().split()
row = lambda name: {'name': f'_ZN{name}E', 'count': int(name in executed), 'filenames': ['/x/services/sim/src/a.cpp']}
print(json.dumps({'data': [{'functions': [row(name) for name in ('5Owner3One', '5Owner3Two')]}]}))
"""
SLICES = {'legacy-data': {'Owner': ['One']}, 'target-data': {'Owner': ['Two']}}


class SharedExport(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        for name, text in (('llvm-profdata', MERGE), ('llvm-cov', EXPORT), ('program', '')):
            (self.root / name).write_text(text)
            (self.root / name).chmod(0o755)
        (self.root / 'run').mkdir()
        (self.root / 'run/1.profraw').write_text('5Owner3One')

    def judge(self, name, **environment):
        output = self.root / name
        command = ['audit', '--slice', name, '--binary', str(self.root / 'program'), '--profiles', str(self.root / 'run'),
                   '--output', str(output)]
        with patch.object(sys, 'argv', command), patch.object(audit, 'required_methods', SLICES.__getitem__), \
                patch.dict(os.environ, PATH=f"{self.root}:{os.environ['PATH']}", **environment), \
                contextlib.redirect_stdout(io.StringIO()):
            return audit.main(), json.loads((output / 'execution.json').read_text())['methods'][0]['count']

    def exports(self):
        calls = self.root / 'llvm-cov.calls'
        return len(calls.read_text()) if calls.is_file() else 0

    def test_each_slice_is_judged_on_one_export(self):
        self.assertEqual((0, 1), self.judge('legacy-data'))
        self.assertEqual((1, 0), self.judge('target-data'), 'a method that did not run still fails its slice')
        self.assertEqual(1, self.exports())
        for name in SLICES:
            self.assertTrue((self.root / name / 'coverage.json').is_file() and (self.root / name / 'execution.profdata').is_file())

    def test_other_profiles_or_another_program_are_exported_again(self):
        self.judge('legacy-data')
        (self.root / 'run/2.profraw').write_text('5Owner3Two')
        self.assertEqual((0, 1), self.judge('target-data'))
        (self.root / 'run/1.profraw').write_text('nothing')
        self.assertEqual((1, 0), self.judge('legacy-data'))
        (self.root / 'program').write_text('rebuilt')
        self.judge('legacy-data')
        self.assertEqual(4, self.exports())

    def test_failed_export_is_not_reused(self):
        with self.assertRaises(Exception):
            self.judge('legacy-data', EXPORT_FAILS='1')
        self.assertEqual((0, 1), self.judge('legacy-data'))
        self.assertEqual(2, self.exports())


if __name__ == '__main__':
    unittest.main()
