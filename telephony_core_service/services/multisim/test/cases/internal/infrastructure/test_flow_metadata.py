"""Exercise traceability validation without changing registered SIM cases."""

import json
import re
import subprocess
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'scripts'))
from test_flow_catalog import load_flows, parse_block, registered_id, source_symbol


class TestFlowMetadata(unittest.TestCase):
    def test_read_one_case_by_exact_source_id(self):
        script = Path(__file__).resolve().parents[3] / 'scripts' / 'test_flow_catalog.py'
        case = 'AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry'
        cmd = [sys.executable, '-B', str(script), '--case']
        result = subprocess.run(cmd + [case], capture_output=True, text=True, check=True)
        self.assertEqual(json.loads(result.stdout), load_flows()[case])
        for args in [['AF2Primary.*'], [case, '--check']]:
            self.assertEqual(subprocess.run(cmd + args, capture_output=True).returncode, 2)

    def test_distinguishes_registered_parameterized_instances(self):
        rows = {'Suite.Values': {'macro': 'TEST_P'}, 'Suite.Plain': {'macro': 'TEST'}}
        self.assertEqual(registered_id('Inputs/Suite.Values/NamedInput', rows), 'Suite.Values')
        self.assertEqual(registered_id('Suite.Values/0', rows), 'Suite.Values')
        self.assertEqual(registered_id('Suite.Plain/0', rows), 'Suite.Plain/0')

    def test_rejects_mismatched_id(self):
        flow = load_flows()['TargetTopologyIntegration.T1ConfirmedNotAppliedDoesNotCreateBinding']
        path = Path(__file__).resolve().parents[3] / flow['test_source']
        text = path.read_text()
        block = re.search(r'^// id: ' + re.escape(flow['test_id']) +
                          r'$.*?^// SIM_TEST_FLOW_END$', text, re.MULTILINE | re.DOTALL)
        fields = block[0].removesuffix('// SIM_TEST_FLOW_END').rstrip()
        with self.assertRaisesRegex(ValueError, 'must match GoogleTest declaration'):
            parse_block(fields, 'TargetTopologyIntegration', 'UnregisteredName',
                        'TEST', flow['test_source'], flow['test_line'])

    def test_rejects_a_test_path_as_production_source(self):
        with self.assertRaisesRegex(ValueError, 'invalid production source'):
            source_symbol('test/cases/target/account/discovery/topology_service_test.cpp',
                          'SimTopologyService::DiscoverAccount')
