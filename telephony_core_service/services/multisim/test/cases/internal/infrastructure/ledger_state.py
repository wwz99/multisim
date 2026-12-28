"""
The live ledger with the progress that these self-tests were written against.

Cards go on being delivered. A test that needs an open card, a missing gap or a waiting predecessor starts from this
state, so that no delivery makes a self-test fail. The rules of the ledger stay the live ones; what cards may change in it
comes from one commit of main. Checks of the real progress read the live ledger (test_task_board.Live).
Tests that compare the ledger with scenarios, variants and sources take all of them from that commit (FrozenSources).
"""
import copy
import functools
import io
import json
import subprocess
import tarfile
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

REPO = next(path for path in Path(__file__).resolve().parents if (path / '.vscode/tasks.json').is_file())
LEDGER = 'telephony_core_service/docs/SIM_Migration_Tasks.json'
# The last main before cards were delivered through deliver.py.
START = '9a9f196a5b82fc21f1c1b85f1a10d712b70d95b0'
# The sections that delivery_rules.ledger_problems opens to a card.
PROGRESS = ('tasks', 'behavior_facts', 'ai_decisions', 'legacy_test_claims', 'legacy_evidence_review', 'target_reverse')


def git(*args):
    done = subprocess.run(['git', '-C', str(REPO), *args], capture_output=True)
    if done.returncode:
        raise RuntimeError(f'the self-tests need the full history: {done.stderr.decode().strip()}')
    return done.stdout


@functools.lru_cache(maxsize=1)
def start():
    return json.loads(git('show', f'{START}:{LEDGER}'))


@functools.lru_cache(maxsize=1)
def sources():
    """Unpacks the sources and the test configuration of the start once for all tests of a process."""
    place = tempfile.TemporaryDirectory(prefix='multisim-start-')
    listed = git('archive', START, 'telephony_core_service/services', 'telephony_core_service/utils',
                 ':(exclude)telephony_core_service/services/multisim/test/docs')
    with tarfile.open(fileobj=io.BytesIO(listed)) as archive:
        archive.extractall(place.name, filter='data')
    return place


class FrozenSources(unittest.TestCase):
    """
    Lets the scripts under test read sources, scenarios and variants of the start; their rules stay the live ones.

    A delivered card adds scenarios, connects a Target or renames a function. None of that may decide these cases.
    """
    SCRIPTS = ()

    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        core, place = REPO / 'telephony_core_service', Path(sources().name)
        for script in cls.SCRIPTS:
            for name, value in list(vars(script).items()):
                if isinstance(value, Path) and value.is_relative_to(core) and not value.is_relative_to(core / 'docs'):
                    cls.enterClassContext(patch.object(script, name, place / value.relative_to(REPO)))
                elif name == 'load_tasks':
                    cls.enterClassContext(patch.object(script, name, lambda: copy.deepcopy(start())))
        cls.forget()
        # Runs before the paths are restored; nothing reads a file in between.
        cls.addClassCleanup(cls.forget)

    @classmethod
    def forget(cls):
        for script in cls.SCRIPTS:
            for value in vars(script).values():
                if callable(getattr(value, 'cache_clear', None)):
                    value.cache_clear()


def before_deliveries(ledger):
    """
    Returns a copy of a ledger in which every card stands where it stood at the start.

    Decisions that were registered later are left out, resolved or not: no fact of the start refers to them, and the
    ledger check rejects a decision without that link.
    """
    data = {name: value for name, value in ledger.items() if name not in PROGRESS}
    data = copy.deepcopy({**data, **{name: start()[name] for name in PROGRESS}, 'fence_objections': {}})
    known = start()['decision_register']['items']
    register = data['decision_register']
    register['items'] = {key: row for key, row in register['items'].items() if key in known}
    return {name: data[name] for name in ledger}
