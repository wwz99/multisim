"""The times of a delivery: every stage is booked, compiling and linking are told apart, the table shows slow parts."""
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'scripts'))
import build_replacement  # noqa: E402
import delivery_times as times  # noqa: E402


class TimesTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)

    def test_build_is_split_into_compiling_and_linking(self):
        row = '{}\t{}\t1\t{}\tabc\n'
        log = self.root / '.ninja_log'
        log.write_text('# ninja log v5\n' + row.format(0, 5000, 'obj/a.o'))
        before = build_replacement.ninja_log(self.root)
        # Two objects side by side, a pause, and two programs of which one starts while the other links.
        log.write_text(log.read_text() + row.format(0, 4000, 'obj/b.o') + row.format(1000, 6000, 'obj/c.o')
                       + row.format(8000, 18000, 'program') + row.format(10000, 20000, 'libsim.so') + row.format(0, 1, 'obj/x.stamp'))
        stages = build_replacement.stage_seconds(before, build_replacement.ninja_log(self.root))
        self.assertEqual({'seconds': 6.0, 'steps': 2, 'longest_step_seconds': 5.0}, stages['compile'], 'a.o was not built again')
        self.assertEqual({'seconds': 12.0, 'steps': 2, 'longest_step_seconds': 10.0}, stages['link'])
        self.assertEqual({}, build_replacement.ninja_log(self.root / 'missing'))

    def test_parts_of_a_report_are_named(self):
        report = self.root / 'result.json'
        report.write_text(json.dumps({
            'build': {'ninja': {'stages': {'compile': {'seconds': 30, 'steps': 4}, 'link': {'seconds': 0, 'steps': 0}}}},
            'commands': [{'name': 'target-sim_test_target_host', 'seconds': 8.25}, {'name': 'architecture', 'seconds': 99},
                         {'file': 'test_deliver.py', 'seconds': 3}, {'file': 'test_deliver.py', 'seconds': 5}],
            'results': [{'id': 'BV-X', 'seconds': 11}]}))
        (self.root / 'architecture').mkdir()
        (self.root / 'architecture/times.json').write_text('{"syntax": 7}')
        self.assertEqual({'编译': 30, 'target-sim_test_target_host': 8.2, 'test_deliver.py': 5, 'BV-X': 11, '架构 syntax': 7},
                         times.parts_of('target', report))
        self.assertEqual({}, times.parts_of('target', self.root / 'elsewhere/none'))

    def test_table_names_rounds_reused_results_and_slow_parts(self):
        clock = times.Times()
        clock.rounds = 1
        clock.book('排队', 65)
        clock.book('target', 125, parts={'链接': 100, '编译': 0.4})
        clock.rounds = 2
        clock.book('target', 0, reused=True)
        clock.book('审核会话', 600)
        text = clock.render()
        for part in ('1:05  排队（第 1 轮）', '2:05  target（第 1 轮）', '1:40  链接', '0:00  target（第 2 轮，沿用已有结果）',
                     '10:00  审核会话（第 2 轮）'):
            self.assertIn(part, text)
        self.assertNotIn('编译', text, 'parts below one second are left out')
        self.assertEqual((2, 4), (clock.summary()['rounds'], len(clock.summary()['stages'])))


if __name__ == '__main__':
    unittest.main()
