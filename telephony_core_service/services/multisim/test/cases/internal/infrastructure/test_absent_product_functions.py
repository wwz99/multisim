"""A Host case that reaches a product function without a Host implementation ends at once and names the function."""
from pathlib import Path
import re
import signal
import subprocess
import tempfile
import unittest

HOST = Path(__file__).resolve().parents[3] / 'framework/internal/host'
SOURCE = HOST / 'stubs/absent_product_functions.cpp'
CALLER = """
namespace OHOS { class Parcel { public: bool WriteInt32(int value); }; }
int main() { return OHOS::Parcel().WriteInt32(1) ? 0 : 1; }
"""


class AbsentProductFunctions(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = SOURCE.read_text(encoding='utf-8')
        cls.groups = {name: re.findall(r'"(_Z\w+)"', re.sub(r'"\n\s+"', '', body)) for name, body in
                      re.findall(r'^#ifdef ABSENT_(\w+)\n(.*?)^#endif // ABSENT_\1$', cls.text, re.M | re.S)}

    def test_call_ends_the_program_and_names_the_function(self):
        with tempfile.TemporaryDirectory() as directory:
            caller, program = Path(directory) / 'caller.cpp', Path(directory) / 'program'
            caller.write_text(CALLER)
            subprocess.run(['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-DABSENT_PARCEL_WRITE', str(caller), str(SOURCE),
                            '-o', str(program)], check=True)
            done = subprocess.run([str(program)], capture_output=True, text=True)
        self.assertEqual(-signal.SIGABRT, done.returncode)
        self.assertIn('ABSENT_PRODUCT_FUNCTION OHOS::Parcel::WriteInt32(int)', done.stderr)

    def test_every_entry_belongs_to_one_group(self):
        entries = [name for names in self.groups.values() for name in names]
        self.assertEqual(self.text.count('ABSENT_FUNCTION("'), len(entries))
        self.assertEqual(len(entries), len(set(entries)))

    def test_every_group_is_linked_by_a_program(self):
        used = set()
        for block in re.findall(r'^absent_product_functions\("\w+"\) \{\n(.*?)^\}', (HOST / 'BUILD.gn').read_text(), re.M | re.S):
            used |= set(re.findall(r'"(\w+)"', block))
        self.assertEqual(set(self.groups), used)


if __name__ == '__main__':
    unittest.main()
