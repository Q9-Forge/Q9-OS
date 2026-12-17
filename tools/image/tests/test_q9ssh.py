"""Check command sequencing with local pipes and no network access."""
from pathlib import Path
import sys
import unittest
import tempfile
from unittest.mock import patch
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import q9ssh


class UpdateTests(unittest.TestCase):
    def test_request(self):
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder)/'request'
            cmd = [sys.executable, '-c',
                   "import sys,pathlib;print('q9$ ',flush=True);"
                   "pathlib.Path(sys.argv[1]).write_bytes(sys.stdin.buffer.read(7))",
                   str(output)]
            self.assertEqual(q9ssh.reboot(cmd), 0)
            self.assertEqual(output.read_bytes(), b'reboot\r')
        self.assertEqual(q9ssh.reboot([sys.executable, '-c', 'print("denied")']), 1)

    def test_batch(self):
        for results in ([1], [0, 1], [0, 0]):
            with patch.object(sys, 'argv', ['q9ssh', '--send', 'netip.mod',
                                           '--send', 'q9boot', '--reboot']), \
                 patch.object(Path, 'is_file', return_value=True), \
                 patch.object(sys.stdin, 'isatty', return_value=True), \
                 patch.object(q9ssh.getpass, 'getpass', return_value='192.0.2.1'), \
                 patch.object(q9ssh.subprocess, 'call', side_effect=results) as send, \
                 patch.object(q9ssh, 'reboot', return_value=0) as restart:
                self.assertEqual(q9ssh.main(), results[-1])
                self.assertEqual(send.call_count, len(results))
                self.assertEqual(restart.call_count, int(not results[-1]))
                for call, name in zip(send.call_args_list, ['netip', 'q9boot']):
                    self.assertIn('StrictHostKeyChecking=yes', call.args[0])
                    self.assertTrue(call.args[0][-1].endswith(':'+name))


if __name__ == '__main__':
    unittest.main()
