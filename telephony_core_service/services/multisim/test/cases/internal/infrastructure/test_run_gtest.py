import sys
"""Result protocol regression tests; no SIM business behavior is implemented here."""
import contextlib
import importlib.util
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

script = next(p for p in Path(__file__).resolve().parents if (p/"scripts/_paths.py").is_file()) / 'scripts/run_gtest.py'
sys.path.insert(0, str(script.parent))
spec = importlib.util.spec_from_file_location('isolated_gtest', script)
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)


class ResultProtocol(unittest.TestCase):
    def test_discovery_listing_can_be_reused_without_losing_parameter_names(self):
        listing = 'Fixture.\n  Ordinary\nPrefix/Parameter.\n  Value/0  # GetParam() = 3\n'
        self.assertEqual(runner.parse_listing(listing), ['Fixture.Ordinary', 'Prefix/Parameter.Value/0'])
        with self.assertRaises(RuntimeError):
            runner.parse_listing(listing + '  Value/0\n')

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.xml = Path(self.directory.name) / 'result.xml'

    def classify(self, body='', code=0, name='Selected', status='run'):
        self.xml.write_text('<testsuites><testsuite><testcase classname="Suite" name="' + name +
                            '" status="' + status + '">' + body + '</testcase></testsuite></testsuites>')
        return runner.classify(self.xml, 'Suite.Selected', code)[0]

    def test_exact_case_passes(self):
        self.assertEqual(self.classify(), 'PASS')

    def test_wrong_selected_case_cannot_pass(self):
        self.assertEqual(self.classify(name='Other'), 'FAIL')

    def test_failure_preserves_failure(self):
        self.assertEqual(self.classify('<failure>business assertion</failure>'), 'FAIL')

    def test_exit_failure_overrides_valid_xml(self):
        self.assertEqual(self.classify(code=1), 'FAIL')

    def test_timeout_is_failure(self):
        self.assertEqual(self.classify(code=124), 'FAIL')

    def test_skip_is_unsupported(self):
        self.assertEqual(self.classify('<skipped>Missing test card</skipped>'), 'UNSUPPORTED')

    def test_unexecuted_is_not_pass(self):
        self.assertEqual(self.classify(status='notrun'), 'NOT_RUN')

    def test_crash_after_skip_is_failure(self):
        self.assertEqual(self.classify('<skipped/>', code=-11), 'FAIL')

    def test_missing_and_malformed_xml(self):
        self.assertEqual(runner.classify(self.xml, 'Suite.Selected', 0)[0], 'FAIL')
        self.xml.write_text('truncated')
        self.assertEqual(runner.classify(self.xml, 'Suite.Selected', 0)[0], 'FAIL')

    def test_empty_execution_is_failure(self):
        self.xml.write_text('<testsuites/>')
        self.assertEqual(runner.classify(self.xml, 'Suite.Selected', 0)[0], 'FAIL')


PROGRAM = """#!/usr/bin/env python3
import os, pathlib, sys, time
names = ['Slow', 'A', 'B', 'C', 'D', 'Alone', 'E', 'F']
if '--gtest_list_tests' in sys.argv:
    print('Suite.')
    print(*['  ' + name for name in names], sep='\\n')
    raise SystemExit
case = sys.argv[1].split('=', 1)[1].split('.')[1]
record = pathlib.Path(os.environ['CASE_RECORD'])
start = time.monotonic()
pathlib.Path('own-file').open('x').close()
time.sleep({'Slow': 1.5, 'Alone': 0.3}.get(case, 0.3))
if case != os.environ.get('CASE_LEAVES'):
    os.unlink('own-file')
(record / case).write_text(f'{start} {time.monotonic()}')
failed = case == os.environ.get('CASE_FAILS')
pathlib.Path(sys.argv[2].split(':', 1)[1]).write_text(
    f'<testsuites><testsuite><testcase classname="Suite" name="{case}" status="run">'
    + ('<failure>expected</failure>' if failed else '') + '</testcase></testsuite></testsuites>')
raise SystemExit(int(failed))
"""


class SideBySide(unittest.TestCase):
    """The real runner on a small program whose cases wait, write into their directory and record when they ran."""

    def run_program(self, *options, evidence=('--development-evidence',), **environment):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            program, spans = root / 'program', root / 'spans'
            program.write_text(PROGRAM)
            program.chmod(0o755)
            spans.mkdir()
            command = ['run_gtest.py', '--binary', str(program), '--output', str(root / 'out'), *evidence, *options]
            with patch.object(sys, 'argv', command), patch.dict('os.environ', CASE_RECORD=str(spans), **environment), \
                    patch.object(runner, 'SLOW', ('Suite.Slow',)), patch.object(runner, 'ALONE', ('Suite.Alone',)), \
                    contextlib.redirect_stdout(io.StringIO()):
                code = runner.main()
            report = next((root / 'out').glob('gtest-*/result.json'))
            self.left = sorted(path.parent.name for path in report.parent.glob('*/own-file'))
            self.spans = {path.name: tuple(map(float, path.read_text().split())) for path in spans.iterdir()}
            return code, json.loads(report.read_text())

    def test_result_does_not_depend_on_the_number_of_workers(self):
        rows = []
        for workers in ('1', '8'):
            code, report = self.run_program('--workers', workers)
            self.assertEqual((0, 'PASS', int(workers)), (code, report['status'], report['timings']['execution']['workers']))
            rows.append([(row['id'], row['status'], row['xml'], row['log']) for row in report['cases']])
        self.assertEqual(rows[0], rows[1])
        self.assertEqual([f'Suite.{name}' for name in ('Slow', 'A', 'B', 'C', 'D', 'Alone', 'E', 'F')], [row[0] for row in rows[1]],
                         'the report keeps the order of the program')

    def test_acceptance_run_names_the_program_and_every_source(self):
        code, report = self.run_program('--workers', '8', evidence=())
        self.assertEqual((0, 'PASS', 'full', 8), (code, report['status'], report['evidence'], len(report['cases'])))
        self.assertEqual(64, len(report['binary_sha256']))
        self.assertIn('telephony_core_service/services/multisim/test/scripts/run_gtest.py', report['source_sha256'])

    def test_slow_case_starts_first_and_marked_case_runs_alone(self):
        self.run_program('--workers', '3')
        overlap = lambda one, two: self.spans[one][0] < self.spans[two][1] and self.spans[two][0] < self.spans[one][1]
        others = [name for name in self.spans if name != 'Alone']
        self.assertEqual(8, len(self.spans))
        self.assertTrue(any(overlap('Slow', name) for name in others if name != 'Slow'))
        self.assertFalse(any(overlap('Alone', name) for name in others))
        self.assertLessEqual(sorted(others, key=lambda name: self.spans[name][0]).index('Slow'), 2)

    def test_one_failure_among_parallel_cases_fails_the_run(self):
        code, report = self.run_program('--workers', '8', CASE_FAILS='C')
        self.assertEqual((1, 'FAIL'), (code, report['status']))
        self.assertEqual(['Suite.C'], [row['id'] for row in report['cases'] if row['status'] != 'PASS'])

    def test_every_case_has_a_directory_of_its_own(self):
        self.assertEqual(0, self.run_program('--workers', '8', CASE_LEAVES='B')[0], 'own-file exists once in each directory')
        self.assertEqual(['0002'], self.left, 'files that a case leaves are kept as evidence')


if __name__ == '__main__':
    unittest.main()
