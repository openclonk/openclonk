import argparse
import importlib.util
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('runner',ROOT/'run_tests.py')
runner=importlib.util.module_from_spec(spec);spec.loader.exec_module(runner)

class RunnerTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.addCleanup(self.tmp.cleanup)
        self.root=Path(self.tmp.name)
        self.scenario=self.root/'Source.ocs';self.scenario.mkdir()
        (self.scenario/'Scenario.txt').write_text('[Head]\nTitle=Fixture\n')
        if sys.platform == 'win32':
            popen = subprocess.Popen
            self.enterContext(patch.object(runner.subprocess, 'Popen',
                                           side_effect=lambda args, **kw: popen([sys.executable, *args], **kw)))
    def fake(self,body):
        p=self.root/'engine';p.write_text('#!/usr/bin/env python3\nimport sys,time\n'+body);p.chmod(0o755);return p
    def args(self,engine):
        return argparse.Namespace(scenario=self.scenario,context_root=None,output=self.root/'run',timeout=2,engine=engine,mode='headless',player=None)
    def test_pass_requires_suite_and_shutdown_not_exit_zero(self):
        self.assertTrue(runner.assess('Game started.',0,'headless'))
    def test_error_after_success_is_failure(self):
        text='Game started.\nSA_SUITE_START: 1\nSA_SUITE_PASS\nEngine shut down.\nERROR: bad callback'
        self.assertTrue(runner.assess(text,0,'headless'))
    def test_signature_only_png_rejected(self):
        p=self.root/'truncated.png';p.write_bytes(b'\x89PNG\r\n\x1a\n')
        self.assertFalse(runner.valid_png(p))
    def test_empty_suite_rejected(self):
        text='Game started.\nSA_SUITE_START: 0\nSA_SUITE_PASS\nEngine shut down.'
        self.assertTrue(runner.assess(text,0,'headless'))
    def test_isolated_run_and_eof_shutdown(self):
        engine=self.fake('print("Game started.\\nSA_SUITE_START: 1\\nSA_TEST_PASS: example\\nSA_SUITE_PASS",flush=True)\nsys.stdin.read()\nprint("Engine shut down.",flush=True)\nsys.exit(2)\n')
        result=runner.run(self.args(engine));self.assertTrue(result['success'],result)
        self.assertEqual(result['passed_cases'],['example'])
        self.assertTrue((self.root/'run/Source.ocs/Scenario.txt').exists())
        self.assertFalse((self.scenario/'result.json').exists())
    def test_assertion_failure_survives_zero_exit(self):
        engine=self.fake('print("Game started.\\nSA_SUITE_START: 1\\nSA_TEST_FAIL: bad\\nSA_SUITE_PASS\\nEngine shut down.",flush=True)\n')
        self.assertFalse(runner.run(self.args(engine))['success'])
    def test_timeout_is_failure(self):
        engine=self.fake('time.sleep(10)\n');a=self.args(engine);a.timeout=1
        self.assertIn('Timed out (no completed suite or shutdown)',runner.run(a)['problems'])
    def test_context_dependency_not_silently_dropped(self):
        parent=self.root/'Parent.ocf';parent.mkdir();nested=parent/'Child.ocs';self.scenario.rename(nested)
        a=self.args(self.fake('pass\n'));a.scenario=nested
        with self.assertRaisesRegex(ValueError,'Parent .ocf'):runner.run(a)
    def test_existing_evidence_not_overwritten(self):
        a=self.args(self.fake('pass\n'));a.output.mkdir();(a.output/'keep').write_text('original')
        with self.assertRaises(FileExistsError):runner.run(a)
        self.assertEqual((a.output/'keep').read_text(),'original')
if __name__=='__main__':unittest.main()
