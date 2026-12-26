"""The comparison of two runs sees every kind of difference and does not accept an empty or unfinished run."""
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'scripts'))
import compare_runs  # noqa: E402


class CompareRunsTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root, self.count = Path(directory.name), 0

    def session(self, cases=(('A.a', 'PASS'), ('A.b', 'PASS')), checks=(('target-x', 'PASS'),), methods=(('Owner', 'Run', 'PASS'),),
                defects=(), **fields):
        self.count += 1
        place = self.root / str(self.count)
        (place / 'execution').mkdir(parents=True)
        (place / 'mutation').mkdir()
        (place / 'result.json').write_text(json.dumps({
            'status': 'PASS', 'finished_utc': 'now', 'commands': [{'name': name, 'status': status} for name, status in checks],
            'backend_reports': {'target': {'cases': [{'id': name, 'status': status, 'target': 'program'} for name, status in cases]}},
            **fields}))
        (place / 'execution/execution.json').write_text(json.dumps({'methods': [
            {'owner': owner, 'method': method, 'status': status, 'files': [f'/{self.count}/telephony_core_service/a.cpp']}
            for owner, method, status in methods]}))
        (place / 'mutation/result.json').write_text(json.dumps({'results': [{'id': name, 'status': status} for name, status in defects]}))
        return place / 'result.json'

    def compare(self, old, new):
        return compare_runs.differences(compare_runs.outcomes(old), compare_runs.outcomes(new))

    def test_equal_runs_in_different_places_and_sessions_agree(self):
        split = [self.session(cases=[('A.a', 'PASS')], methods=[]), self.session(cases=[('A.b', 'PASS')])]
        self.assertEqual([], self.compare([self.session()], split))

    def test_every_kind_of_difference_is_listed(self):
        for change, named in (({'cases': [('A.a', 'PASS')]}, 'A.b: PASS -> absent'),
                              ({'cases': [('A.a', 'PASS'), ('A.b', 'FAIL')]}, 'A.b: PASS -> FAIL'),
                              ({'cases': [('A.a', 'PASS'), ('A.b', 'PASS'), ('A.c', 'PASS')]}, 'A.c: absent -> PASS'),
                              ({'methods': [('Owner', 'Run', 'FAIL')]}, 'Owner.Run'), ({'methods': []}, 'Owner.Run'),
                              ({'defects': [('BV-X', 'DETECTED')]}, 'BV-X: absent'), ({'checks': [('target-x', 'FAIL')]}, 'target-x')):
            found = self.compare([self.session()], [self.session(**change)])
            self.assertEqual(1, len(found), change)
            self.assertIn(named, found[0])

    def test_fixed_legacy_defects_count_with_their_expected_exit(self):
        one, two = self.session(), self.session()
        for path, code in ((one, 1), (two, 0)):
            (path.parent / 'mutation/result.json').write_text(json.dumps(
                {'commands': [{'name': 'puk-detected', 'exit_code': code, 'expected_exit_code': 1}]}))
        self.assertEqual(['defect puk-detected: as expected -> unexpected'], self.compare([one], [two]))

    def test_unfinished_or_contradicting_reports_are_refused(self):
        with self.assertRaises(ValueError):
            compare_runs.outcomes([self.session(finished_utc=None, status=None)])
        with self.assertRaises(ValueError):
            compare_runs.outcomes([self.session(), self.session(cases=[('A.a', 'FAIL')])])


if __name__ == '__main__':
    unittest.main()
