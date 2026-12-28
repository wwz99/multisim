"""
A check runs again when anything it reads changed, and only then.

The input list, the read record, Ninja and the reuse of deliver.py are real. The long checks are replaced by small
commands that read chosen files, so that each way of changing an input can be tried.
"""
import contextlib
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parents[3] / 'scripts'
sys.path.insert(0, str(SCRIPTS))
import build_replacement as build  # noqa: E402
import deliver  # noqa: E402
import delivery_rules as rules  # noqa: E402
import gate_inputs as inputs  # noqa: E402

TEST = rules.PREFIX + rules.TEST
SOURCE, HEADER = rules.PREFIX + 'services/multisim/card/a.cpp', rules.PREFIX + 'services/multisim/card/inner.h'
UNUSED, LEGACY = rules.PREFIX + 'services/multisim/card/unused.cpp', rules.PREFIX + 'services/sim/src/old.cpp'
CASE, GN = TEST + 'cases/target/a_test.cpp', rules.PREFIX + 'services/multisim/BUILD.gn'
CONFIG, SCRIPT = TEST + 'config/test_backend.json', TEST + 'scripts/run_gtest.py'
SYNC, PICTURE = TEST + 'scripts/check_upstream_sync.py', rules.PREFIX + 'figures/a.png'
FILES = {SOURCE: '#include "outer.h"\nint main() { return VALUE; }\n', HEADER: '#define VALUE 0\n', UNUSED: 'int unused;\n',
         rules.PREFIX + 'services/multisim/card/outer.h': '#include "inner.h"\n', LEGACY: 'int old;\n', CASE: 'int test;\n',
         GN: 'group("a") {}\n', CONFIG: '{}\n', SCRIPT: 'pass\n', SYNC: 'pass\n', PICTURE: 'picture\n', rules.LEDGER: '{}\n',
         TEST + 'cases/architecture/handoff_baseline.json': '{}\n', rules.PREFIX + 'docs/SIM_Guide.md': 'words\n'}


def recorder(directory):
    return dict(os.environ, SIM_READ_RECORD=str(directory), PYTHONPATH=str(SCRIPTS / 'read_record'))


class ListTest(unittest.TestCase):
    def setUp(self):
        listed = subprocess.run(['git', '-c', 'core.quotepath=off', 'ls-files', '-co', '--exclude-standard'], cwd=deliver.REPO,
                                capture_output=True, text=True, check=True)
        self.tracked = {name for name in listed.stdout.splitlines() if (deliver.REPO / name).is_file()}

    def test_every_check_of_the_list_exists_and_every_area_is_used(self):
        shared = rules.PREFIX + 'services/multisim/test/cases/shared/x.h'
        planned = rules.checks_for([shared])
        self.assertLessEqual(set(inputs.READS), set(planned))
        self.assertLessEqual({name for row in inputs.READS.values() for name in row}, set(inputs.AREAS))
        self.assertEqual({'plain files'}, set(inputs.AREAS) - {name for row in inputs.READS.values() for name in row})

    def test_every_program_that_is_built_is_an_input(self):
        """The sources of a program that this list omits would count as unused, and a change of them as harmless."""
        self.assertEqual(sorted(build.TARGET), sorted(inputs.BUILDS['target']))
        self.assertEqual(sorted([*build.LEGACY, build.PROBE]), sorted(inputs.BUILDS['legacy']))

    def test_file_of_an_unknown_kind_counts_for_every_check(self):
        for name in ('new_directory/x.cpp', rules.PREFIX + 'new.gni', TEST + 'scripts/new_tool.py', TEST + 'config/new.yaml'):
            self.assertIsNone(inputs.area(name), name)
            self.assertTrue(all(inputs.counts(check, name) for check in inputs.READS), name)

    def test_every_present_file_belongs_to_an_area(self):
        self.assertEqual(set(), {name for name in self.tracked if inputs.area(name) is None})

    def test_every_script_is_assigned_on_purpose(self):
        scripts = {name for name in self.tracked if name.startswith(TEST + 'scripts/')}
        self.assertEqual(set(), {name for name in scripts if inputs.area(name) is None},
                         'add the script to the area of the checks that use it')

    def test_light_parts_of_the_real_checks_read_only_listed_files(self):
        """The complete runs are compared by deliver.py each time; these parts are fast enough for every self-test run."""
        structure = ('import run_architecture as a; from _paths import CORE; a.check(CORE / "services/multisim"); '
                     'a.check_language_compliance(CORE / "services/multisim"); a.frozen_baseline()')
        for check, commands in (('architecture', [['-c', structure]]),
                                ('target', [['check_shared_binary.py'], ['update_case_sources.py', '--check'], ['test.py', '--help']]),
                                ('legacy', [['update_case_sources.py', '--check'], ['check_capabilities.py', '--help']])):
            with tempfile.TemporaryDirectory() as directory:
                for command in commands:
                    done = subprocess.run([sys.executable, '-B', *command], cwd=SCRIPTS, env=recorder(directory),
                                          capture_output=True, text=True)
                    self.assertEqual(0, done.returncode, done.stderr)
                reads = inputs.recorded(directory, deliver.REPO)
                self.assertGreater(len(reads & self.tracked), 1)
                self.assertEqual([], inputs.undeclared(check, reads, self.tracked), check)

    def test_modules_that_a_check_imports_are_its_inputs(self):
        """The entry scripts of the builds, with all modules that they load."""
        for name in ('test.py', 'run_gtest.py', 'compare_backends.py', 'audit_replacement_execution.py', 'mutations.py'):
            check = 'legacy_mutation' if name == 'mutations.py' else 'legacy'
            with tempfile.TemporaryDirectory() as directory:
                subprocess.run([sys.executable, '-B', '-c', f'import runpy; runpy.run_path({name!r}, run_name="module")'], cwd=SCRIPTS,
                               env=recorder(directory), capture_output=True, text=True)
                reads = inputs.recorded(directory, deliver.REPO)
                self.assertIn(TEST + 'scripts/' + name, reads)
                self.assertEqual([], inputs.undeclared(check, reads, self.tracked), name)


class RecordTest(unittest.TestCase):
    def reads(self, code):
        with tempfile.TemporaryDirectory() as directory:
            place = Path(directory).resolve()
            for name in ('a', 'b', 'module.py'):
                (place / name).write_text('')
            (place / 'record').mkdir()
            subprocess.run([sys.executable, '-c', code], cwd=place, env=recorder(place / 'record'), check=True)
            return inputs.recorded(place / 'record', place)

    def test_reads_of_every_process_are_recorded(self):
        self.assertEqual({'a', 'b'}, self.reads(
            'import subprocess, sys; open("a").read(); subprocess.run([sys.executable, "-c", "open(\'b\', \'rb\').read()"], check=True)'))

    def test_written_file_is_no_input(self):
        self.assertEqual(set(), self.reads('open("c", "w").write("x")'))

    def test_module_counts_as_its_source_whether_compiled_or_not(self):
        twice = 'import subprocess, sys; [subprocess.run([sys.executable, "-c", "import module"], check=True) for _ in range(2)]'
        self.assertLessEqual({'module.py'}, self.reads(twice))
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory) / '1.txt').write_text('/r/s/__pycache__/gate.cpython-312.pyc\n/other/x\n')
            self.assertEqual({'s/gate.py'}, inputs.recorded(directory, '/r'))

    def test_only_the_report_may_name_files_without_reading_them(self):
        """The hashes of all sources in a report of run_gtest.py are no input; no other script may use this exception."""
        self.assertEqual({'b'}, self.reads('import sys; sys.audit("multisim.provenance", True); open("a").read(); '
                                           'sys.audit("multisim.provenance", False); open("b").read()'))
        users = {path.name for path in SCRIPTS.rglob('*.py') if 'multisim.provenance' in path.read_text(encoding='utf-8')}
        self.assertEqual({'run_gtest.py', 'sitecustomize.py'}, users)


class ReuseTest(unittest.TestCase):
    """One real commit after the other goes through Delivery.check; the check itself is a command that reads files."""

    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name).resolve()
        self.repo = self.root / 'repo'
        self.repo.mkdir()
        self.git('init', '-q', '-b', 'main')
        self.write({**FILES, **{TEST + 'scripts/' + name: (SCRIPTS / name).read_text(encoding='utf-8')
                                for name in ('gate_inputs.py', 'delivery_rules.py', '_paths.py')}})
        self.library = self.root / 'library.h'
        self.library.write_text('\n')
        self.delivery = deliver.Delivery(self.repo, home=self.root / 'state')
        self.count, self.code = self.root / 'count', 'pass'
        self.reads = [SCRIPT, CONFIG, CASE]
        for target, name, value in ((deliver.Delivery, 'command', lambda delivery, name, place, *_: self.command(place)),
                                    (inputs, 'BUILDS', {'target': ('program',), 'legacy': ('program',)})):
            patcher = patch.object(target, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def git(self, *args):
        return subprocess.run(['git', '-C', str(self.repo), '-c', 'user.name=t', '-c', 'user.email=t@example.invalid', *args],
                              capture_output=True, text=True, check=True).stdout.strip()

    def write(self, files):
        for name, text in files.items():
            path = self.repo / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.unlink(missing_ok=True) if text is None else path.write_text(text, encoding='utf-8')
        self.git('add', '-A')
        self.git('commit', '-q', '--allow-empty', '-m', 'change')

    def command(self, place):
        """A check that compiles one program with Ninja, reads some files with Python and may fail."""
        build = self.delivery.home / 'candidate/out/build'
        script = (f"import subprocess, sys\nfor name in {self.reads!r}: open({str(place)!r} + '/' + name).read()\n"
                  f"open({str(self.count)!r}, 'a').write('x')\n"
                  f"subprocess.run(['ninja', '-C', {str(build)!r}, 'program'], check=True)\n{self.code}\n")
        build.mkdir(parents=True, exist_ok=True)
        flags = f'-include {self.library}'
        (build / 'build.ninja').write_text(
            f'rule cc\n  command = clang++ {flags} -MMD -MF $out.d -c $in -o $out\n  deps = gcc\n  depfile = $out.d\n'
            f'rule link\n  command = clang++ $in -o $out\nbuild a.o: cc {place / SOURCE}\nbuild program: link a.o\n')
        (build / 'build.ninja.d').write_text(f'build.ninja: {place / GN}\n')
        return [sys.executable, '-B', '-c', script]

    def run_check(self, name='target'):
        """Returns (times the check really ran so far, printed text, exit code)."""
        head, text = self.git('rev-parse', 'HEAD'), io.StringIO()
        place = self.delivery.clone('candidate/repo', head, head)
        with contextlib.redirect_stdout(text):
            row = self.delivery.check(name, 'P1', head, head, {'place': place, 'variants': []})
        return len(self.count.read_text()) if self.count.is_file() else 0, text.getvalue(), row['exit']

    def test_unchanged_input_is_not_checked_twice(self):
        first = self.git('rev-parse', 'HEAD')
        self.assertEqual(1, self.run_check()[0])
        for change in ({}, {PICTURE: 'other\n'}, {rules.PREFIX + 'docs/SIM_Guide.md': 'other\n'}, {SYNC: 'other\n'}, {UNUSED: 'int other;\n'},
                       {LEGACY: 'int other;\n'}):
            self.write(change)
            count, text, code = self.run_check()
            self.assertEqual((1, 0), (count, code), (change, text))
            self.assertIn('输入未变，沿用', text)
            self.assertIn(first[:12], text, 'the reused result is named')

    def test_changed_input_is_checked_again(self):
        self.run_check()
        for number, change in enumerate((
                {SOURCE: FILES[SOURCE] + '// changed\n'}, {HEADER: '#define VALUE 0 // changed\n'}, {CASE: 'int changed;\n'},
                {GN: 'group("b") {}\n'}, {SCRIPT: 'changed\n'}, {CONFIG: '{"changed": 1}\n'}, {'new/kind.xyz': 'unknown\n'},
                {rules.PREFIX + 'services/multisim/card/new.cpp': 'int added;\n'}, {UNUSED: None}), 2):
            self.write(change)
            self.assertEqual(number, self.run_check()[0], change)
            self.assertEqual(number, self.run_check()[0], 'and once only')

    def test_tool_and_library_versions_are_inputs(self):
        self.run_check()
        self.library.write_text('// another version\n')
        self.assertEqual(2, self.run_check()[0], 'a header outside the repository')
        with patch.object(inputs, 'tool_versions', lambda: 'another compiler'):
            self.assertEqual(3, self.run_check()[0])
        self.assertIn('clang', subprocess.run(['clang++', '--version'], capture_output=True, text=True).stdout)

    def test_the_command_is_an_input(self):
        self.run_check()
        self.code = 'print("another option")'
        self.assertEqual(2, self.run_check()[0])

    def test_raw_coverage_is_removed_when_the_check_ends(self):
        """Each case leaves about 2 MB, a delivery some thousand cases; only the audits of the same run read them."""
        results = self.delivery.home / 'candidate/results'
        direct = self.delivery.home / 'review/out/build/profiles/direct-7.profraw'  # A program that a reviewer started itself.
        direct.parent.mkdir(parents=True)
        for code in (0, 1):
            direct.write_text('raw')
            session = results / f'sim-{code}/target/program/gtest-1'
            self.code = (f"from pathlib import Path\nplace = Path({str(session)!r})\nplace.mkdir(parents=True)\n"
                         f"for name in ('coverage-7.profraw', 'execution.profdata', 'result.json', '0001.log'):\n"
                         f"    (place / name).write_text(name)\nsys.exit({code})")
            self.assertEqual(code, self.run_check()[2])
            self.assertEqual(['0001.log', 'execution.profdata', 'result.json'], sorted(path.name for path in session.iterdir()))
            self.assertFalse(direct.exists())

    def test_the_recorder_is_an_input(self):
        lines = self.git('ls-tree', '-r', 'HEAD').splitlines()
        before = inputs.mark('target', 'command', lines)
        with patch.object(inputs, 'OWN', inputs.OWN[:1]):
            self.assertNotEqual(before, inputs.mark('target', 'command', lines))
        self.assertEqual({'gate_inputs.py', 'sitecustomize.py'}, {path.name for path in inputs.OWN})

    def test_failed_or_interrupted_check_runs_again(self):
        self.code = 'raise SystemExit(1)'
        self.assertEqual((1, 1), self.run_check()[::2])
        self.assertEqual((2, 1), self.run_check()[::2], 'a failure is never a stored result')
        self.code = 'import os, signal; os.kill(os.getpid(), signal.SIGKILL)'
        self.assertEqual(3, self.run_check()[0])
        self.assertEqual(4, self.run_check()[0], 'neither is a killed run')
        moved = "import subprocess; subprocess.run(['git', '-C', %r, 'rm', '-q', '--cached', %r], check=True)" % (
            str(self.delivery.home / 'candidate/repo'), SYNC)
        self.code = moved
        with self.assertRaises(deliver.Stop):
            self.run_check()
        with self.assertRaises(deliver.Stop):
            self.run_check()
        self.assertEqual(6, len(self.count.read_text()), 'nor a run on a working copy that moved')

    def test_result_with_a_changed_log_is_not_reused(self):
        self.run_check()
        for log in (self.delivery.home / 'logs').glob('*.log'):
            log.write_text('edited')
        self.assertEqual(2, self.run_check()[0])

    def test_result_of_a_commit_that_this_clone_lacks_is_not_reused(self):
        """All checkouts of a machine share the results, but a reviewer has to be able to look at the commit."""
        self.run_check()
        shutil.rmtree(self.repo / '.git')
        self.git('init', '-q', '-b', 'main')
        self.git('add', '-A')
        self.git('commit', '-q', '-m', 'the same files in another history')
        shutil.rmtree(self.delivery.home / 'candidate/repo')
        self.assertEqual(2, self.run_check()[0])

    def test_report_of_an_amended_commit_is_not_reused(self):
        """The admission of a business card takes only reports of commits in the history of the candidate."""
        for name in ('both', 'mutation'):
            self.count.unlink(missing_ok=True)
            self.write({SOURCE: f'int main() {{}}  // {name}\n'})
            self.run_check(name)
            self.git('commit', '-q', '--allow-empty', '-m', 'only a record')
            self.assertEqual(1, self.run_check(name)[0], 'the commit is still part of the history')
            self.git('reset', '-q', '--hard', 'HEAD~1')
            self.git('commit', '-q', '--amend', '-m', 'other words')
            self.assertEqual(2, self.run_check(name)[0], name)

    def test_read_outside_the_list_stops_the_delivery(self):
        self.reads = [SCRIPT, SYNC]
        with self.assertRaises(deliver.Stop) as stopped:
            self.run_check()
        self.assertIn(SYNC, str(stopped.exception))
        self.assertEqual([], list(self.delivery.results.glob('*')) if self.delivery.results.is_dir() else [])

    def test_read_that_only_the_candidate_lists_is_not_reused(self):
        """The list of main decides what is reused; the candidate can extend its own list in the same delivery."""
        self.reads = [SCRIPT, SYNC]
        path = self.repo / TEST / 'scripts/gate_inputs.py'
        text = path.read_text(encoding='utf-8')
        self.write({TEST + 'scripts/gate_inputs.py': text.replace("RUN = (", "RUN = ('record tools', ", 1)})
        count, shown, code = self.run_check()
        self.assertEqual((1, 0), (count, code))
        self.assertIn('不供以后沿用', shown)
        self.assertEqual(2, self.run_check()[0])

    def test_build_that_ninja_cannot_explain_is_not_reused(self):
        self.code = f"import pathlib; pathlib.Path({str(self.delivery.home / 'candidate/out/build/build.ninja.d')!r}).unlink()"
        self.assertEqual(1, self.run_check()[0])
        self.assertEqual(2, self.run_check()[0])

    def test_architecture_runs_again_for_production_code_only(self):
        self.reads = [SOURCE]
        self.run_check('architecture')
        self.write({SYNC: 'other\n'})
        self.assertEqual(1, self.run_check('architecture')[0])
        self.write({UNUSED: 'int other;\n'})
        self.assertEqual(2, self.run_check('architecture')[0])

    def test_replay_of_the_closed_history_runs_once(self):
        self.reads = [TEST + 'cases/architecture/handoff_baseline.json']
        self.run_check('baseline')
        self.write({SOURCE: 'int main() {}\n', SCRIPT: 'other\n', rules.LEDGER: '{"a": 1}\n'})
        self.assertEqual(1, self.run_check('baseline')[0])
        self.write({TEST + 'cases/architecture/handoff_baseline.json': '{"commit": 1}\n'})
        self.assertEqual(2, self.run_check('baseline')[0])

    def test_another_checkout_of_this_machine_uses_the_same_results(self):
        self.run_check()
        other = deliver.Delivery(self.repo, home=self.root / 'other')
        other.results, self.delivery = self.delivery.results, other
        self.assertEqual(1, self.run_check()[0])


if __name__ == '__main__':
    unittest.main()
