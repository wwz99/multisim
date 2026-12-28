"""
Writes down which files the Python processes of a check read. deliver.py puts this directory on PYTHONPATH.

Python loads this module at the start of every process, so the processes that a check starts are covered as well. Each
process appends to a file of its own below SIM_READ_RECORD; without that variable nothing happens. Files that git, the
compiler or a test program read are not seen here: gate_inputs.py takes those of a build from Ninja. A script that only
hashes files to name them in its report says so with the audit event multisim.provenance.
"""
import os
import sys


def start(directory):
    """Installs the hook; a path is written once, at the moment it is opened, so that a killed process loses nothing."""
    log = os.open(os.path.join(directory, f'{os.getpid()}-{os.urandom(4).hex()}.txt'), os.O_WRONLY | os.O_CREAT | os.O_APPEND, 0o644)
    seen, provenance = set(), [False]

    def opened(event, details):
        if event == 'multisim.provenance':
            provenance[0] = details[0]
            return
        if provenance[0]:
            return
        if event == 'open':
            path, _, flags = details
            writes = isinstance(flags, int) and flags & os.O_ACCMODE == os.O_WRONLY
        elif event == 'cpython.run_file':
            path, writes = details[0], False
        else:
            return
        if writes or not isinstance(path, (str, bytes)):
            return
        name = os.path.abspath(os.fsdecode(path))
        if name not in seen:
            seen.add(name)
            os.write(log, os.fsencode(name) + b'\n')

    sys.addaudithook(opened)


if os.environ.get('SIM_READ_RECORD'):
    start(os.environ['SIM_READ_RECORD'])
