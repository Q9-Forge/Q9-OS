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
            self.assertEqual(q9ssh.authenticated_prompt(cmd, True), 0)
            self.assertEqual(output.read_bytes(), b'reboot\r')
        self.assertEqual(q9ssh.authenticated_prompt([sys.executable, '-c', 'print("denied")'], True), 1)

    def test_address_reboot_without_terminal(self):
        with patch.object(sys, 'argv', ['q9ssh', '--address', '192.0.2.2', '--reboot']), \
             patch.object(Path, 'is_file', return_value=True), \
             patch.object(sys.stdin, 'isatty', return_value=False), \
             patch.object(q9ssh.getpass, 'getpass') as prompt, \
             patch.object(q9ssh, 'authenticated_prompt', return_value=0) as reboot:
            self.assertEqual(q9ssh.main(), 0)
            prompt.assert_not_called()
            self.assertEqual(reboot.call_args.args[0][-1], 'q9@192.0.2.2')
            self.assertTrue(reboot.call_args.args[1])

    def test_discovery(self):
        local = q9ssh.ipaddress.IPv4Interface('192.0.2.1/24')
        nonce = bytes(16)
        reply = b'Q9SSH!01' + nonce
        peer = ('192.0.2.2', 2222)
        for sender in [('192.0.2.1', 2222), ('192.0.2.255', 2222), ('192.0.2.2', 2223),
                       ('192.0.2.0', 2222), ('198.51.100.2', 2222)]:
            self.assertIsNone(q9ssh.candidate(reply, sender, nonce, local))
        for data in [reply[:-1], reply+b'x', b'Q9SSH?01'+nonce, reply[:-1]+b'x']:
            self.assertIsNone(q9ssh.candidate(data, peer, nonce, local))
        for second in [peer, ('192.0.2.3', 2222)]:
            with patch.object(q9ssh.secrets, 'token_bytes', return_value=nonce), \
                 patch.object(q9ssh.select, 'select', side_effect=[([1],[],[]), ([1],[],[]), ([],[],[])]), \
                 patch.object(q9ssh.socket, 'socket') as sock:
                sock.recvfrom.side_effect = [(reply,peer),(reply,second)]
                if peer == second:
                    self.assertEqual(str(q9ssh.locate(sock,local,1)),peer[0])
                else:
                    with self.assertRaises(ValueError):
                        q9ssh.locate(sock,local,1)
                sock.sendto.assert_called_once_with(b'Q9SSH?01'+nonce, ('255.255.255.255',2222))

    def test_select_enrolled_device(self):
        local = q9ssh.ipaddress.IPv4Interface('192.0.2.1/24')
        peer = ('192.0.2.2', 2222)
        nonce, public = bytes(range(16)), b'test public key'
        tag = q9ssh.hashlib.sha256(nonce + public).digest()[:16]
        response = b'Q9SSH!02' + nonce + tag
        with patch.object(q9ssh.secrets, 'token_bytes', return_value=nonce), \
             patch.object(q9ssh.select, 'select', side_effect=[([1],[],[]), ([],[],[])]), \
             patch.object(q9ssh.socket, 'socket') as sock:
            sock.recvfrom.return_value = response, peer
            self.assertEqual(str(q9ssh.locate(sock, local, 1, public)), peer[0])
            sock.sendto.assert_called_once_with(b'Q9SSH?02'+nonce+tag, ('255.255.255.255',2222))
        self.assertIsNone(q9ssh.candidate(response, peer, nonce+bytes(16), local))
        self.assertIsNone(q9ssh.candidate(b'Q9SSH!01'+nonce, peer, nonce+tag, local))

    def test_file_copy(self):
        address, identity = '192.0.2.1', Path('key')
        remote = '/dd/scripts/demo'
        with tempfile.TemporaryDirectory() as tmp:
            local = Path(tmp)/'test'
            for bad in ('/dd/SYS/key', '/dd/scripts/../foo', '/dd/scripts/',
                        '/dd/games/*', '/dd/cmds/foo.', '/dd/files/a b'):
                with self.assertRaises(ValueError):
                    q9ssh.command(address, identity, local, bad)
            def receive(cmd):
                self.assertTrue(cmd[-2].endswith(':'+remote))
                self.assertIn('StrictHostKeyChecking=yes', cmd)
                Path(cmd[-1]).write_bytes(b'demo')
                return 0
            with patch.object(q9ssh.subprocess, 'call', return_value=1):
                self.assertEqual(q9ssh.copy_file(address, identity, None, [remote,local]), 1)
                self.assertFalse(local.exists())
            with patch.object(q9ssh.subprocess, 'call', side_effect=receive):
                self.assertEqual(q9ssh.copy_file(address, identity, None, [remote,local]), 0)
                self.assertEqual(local.read_bytes(), b'demo')
                self.assertEqual(local.stat().st_mode & 0o777, 0o600)
                with self.assertRaises(ValueError):
                    q9ssh.copy_file(address, identity, None, [remote,local])
            with patch.object(q9ssh.subprocess, 'call', return_value=0) as send:
                self.assertEqual(q9ssh.copy_file(address, identity, [local,remote], None), 0)
                self.assertTrue(send.call_args.args[0][-1].endswith(':'+remote))

    def test_inventory(self):
        def reply(status, data=b''):
            return q9ssh.subprocess.CompletedProcess([], status, data)
        with patch.object(q9ssh.subprocess, 'run', side_effect=[
                reply(255), reply(0, b'a'*64 + b' S\n')]) as query, patch.object(q9ssh.time, 'sleep'):
            self.assertEqual(q9ssh.inventory(['ssh'], 'netip'), ('a'*64, 'S'))
            self.assertEqual(query.call_count, 2)
        for result in [reply(216), reply(0, b'short'), reply(0, b'0'*64 + b' ?\n')]:
            with patch.object(q9ssh.subprocess, 'run', return_value=result) as query:
                with self.assertRaises(ValueError):
                    q9ssh.inventory(['ssh'], 'netip')
                self.assertEqual(query.call_count, 1)

    def test_sync(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/'ping.mod'
            path.write_bytes(b'sample')
            digest = q9ssh.hashlib.sha256(b'sample').hexdigest()
            args = ('192.0.2.1', Path('key'), [(path,'ping')])
            old = ('0'*64, 'L')
            new = (digest, 'L')
            for reports, sends, restarts, preview in [
                    ([new], 0, 0, False), ([(digest,'S'),new], 0, 2, False), ([old], 0, 0, True),
                    ([old,new,new], 1, 2, False),
                    ([('0'*64,'-'),(digest,'-')], 1, 0, False)]:
                with patch.object(q9ssh,'inventory',side_effect=reports), \
                     patch.object(q9ssh.subprocess,'call',return_value=0) as transfer, \
                     patch.object(q9ssh,'authenticated_prompt',return_value=0) as reboot, \
                     patch.object(q9ssh.time,'sleep'):
                    self.assertEqual(q9ssh.synchronize(*args,restart=True,dry_run=preview),0)
                    self.assertEqual(transfer.call_count,sends)
                    self.assertEqual(reboot.call_count,restarts)
            with patch.object(q9ssh,'inventory',return_value=old), \
                 patch.object(q9ssh.subprocess,'call',return_value=0), \
                 patch.object(q9ssh,'authenticated_prompt') as reboot:
                with self.assertRaises(ValueError):
                    q9ssh.synchronize(*args,restart=True)
                reboot.assert_not_called()
            with patch.object(q9ssh,'inventory',side_effect=[('-'*64,'-'),(digest,'-')]), \
                 patch.object(q9ssh.subprocess,'call',return_value=0) as transfer:
                q9ssh.synchronize(*args[:2],[(path,'/dd/scripts/demo')])
                self.assertTrue(transfer.call_args.args[0][-1].endswith(
                    ':/sync/'+'-'*64+digest+'/dd/scripts/demo'))

    def test_batch(self):
        for results in ([1], [0, 1], [0, 0]):
            with patch.object(sys, 'argv', ['q9ssh', '--send', 'netip.mod',
                                           '--send', 'q9boot', '--reboot']), \
                 patch.object(Path, 'is_file', return_value=True), \
                 patch.object(sys.stdin, 'isatty', return_value=True), \
                 patch.object(q9ssh.getpass, 'getpass', return_value='192.0.2.1'), \
                 patch.object(q9ssh.subprocess, 'call', side_effect=results) as send, \
                 patch.object(q9ssh, 'authenticated_prompt', return_value=0) as restart:
                self.assertEqual(q9ssh.main(), results[-1])
                self.assertEqual(send.call_count, len(results))
                self.assertEqual(restart.call_count, int(not results[-1]))
                for call, name in zip(send.call_args_list, ['netip', 'q9boot']):
                    self.assertIn('StrictHostKeyChecking=yes', call.args[0])
                    self.assertIn('nrequests=1', call.args[0])
                    self.assertIn('buffer=16384', call.args[0])
                    self.assertNotIn('-l', call.args[0])
                    self.assertTrue(call.args[0][-1].endswith(':'+name))


if __name__ == '__main__':
    unittest.main()
