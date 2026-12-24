"""The runner of the gate self-tests: a file that fails or runs nothing fails the gate."""
import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'scripts'))
import technical  # noqa: E402

CASE = 'import unittest\nclass T(unittest.TestCase):\n    def test_x(self):\n        self.assertTrue({})\n'


class TechnicalTest(unittest.TestCase):
    def run_suite(self, *options, **files):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name, text in files.items():
                (root / f'{name}.py').write_text(text)
            with patch.object(technical, 'SUITE', root), patch.object(sys, 'argv', ['technical.py', '--output', f'{root}/out', *options]), \
                    contextlib.redirect_stdout(io.StringIO()):
                code = technical.main()
            result = json.loads((root / 'out/result.json').read_text())
            self.left, self.commands = sorted(path.name for path in root.glob('ran-*')), len(result['commands'])
            return code, result['status']

    def test_every_file_has_to_pass_and_to_run_something(self):
        good = CASE.format(True)
        self.assertEqual((0, 'PASS'), self.run_suite(test_a=good))
        self.assertEqual((1, 'FAIL'), self.run_suite(test_a=good, test_b=CASE.format(False)))
        self.assertEqual((1, 'FAIL'), self.run_suite(test_a=good, test_b='import unittest\n'))

    def test_file_that_runs_nothing_fails_whatever_python_reports(self):
        self.assertEqual(1, technical.exit_code(0, '\nRan 0 tests in 0.000s\n\nOK\n'))
        self.assertEqual(0, technical.exit_code(0, '\nRan 10 tests in 0.000s\n\nOK\n'))
        self.assertEqual(3, technical.exit_code(3, '\nRan 1 test in 0.000s\n'))

    def test_split_file_runs_every_case_exactly_once(self):
        case = 'import pathlib, unittest\nclass T(unittest.TestCase):\n' + ''.join(
            f'    def test_{name}(self):\n        (pathlib.Path(__file__).parent / "ran-{name}").open("x").close()\n' for name in 'abcde')
        with patch.object(technical, 'SPLIT', {'test_a.py': 2}):
            self.assertEqual((0, 'PASS'), self.run_suite(test_a=case, test_b=CASE.format(True)))
            self.assertEqual([['ran-a', 'ran-b', 'ran-c', 'ran-d', 'ran-e'], 4], [self.left, self.commands])
            self.assertEqual((1, 'FAIL'), self.run_suite(test_a=case + '        self.fail()\n'))
            self.assertEqual((1, 'FAIL'), self.run_suite(test_a='import nothing_of_this_name\n'), 'a file that cannot be loaded')
            self.assertEqual((1, 'FAIL'), self.run_suite(test_a='import unittest\n'))

    def test_named_files_run_alone_and_an_unknown_name_fails(self):
        good = CASE.format(True)
        self.assertEqual((0, 'PASS'), self.run_suite('--only', 'test_a', test_a=good, test_b=CASE.format(False)))
        self.assertEqual((1, 'FAIL'), self.run_suite('--only', 'test_b', test_a=good, test_b=CASE.format(False)))
        with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
            self.run_suite('--only', 'test_c', test_a=good)


if __name__ == '__main__':
    unittest.main()
