"""Exercise private enrollment in a disposable pseudo-terminal with dummy inputs."""
import os
from pathlib import Path
import pty
import subprocess
import select
import sys
import tempfile
import termios
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import wifi_profile


class Enrollment(unittest.TestCase):
    def run_prompt(self, root, fields, status):
        fd, slave = pty.openpty()
        script = """
import sys
from pathlib import Path
import wifi_profile
try:
    wifi_profile.enroll(Path(sys.argv[1]))
except ValueError:
    sys.exit(2)
except FileExistsError:
    sys.exit(3)
"""
        proc = subprocess.Popen([sys.executable, '-c', script, str(root)],
                                cwd=Path(__file__).resolve().parents[1],
                                start_new_session=True, stdin=slave,stdout=slave,stderr=slave)
        os.close(slave)
        transcript = bytearray()
        try:
            for field in fields:
                mark = len(transcript)
                while b'(hidden): ' not in transcript[mark:]:
                    self.assertTrue(select.select([fd], [], [], 5)[0])
                    block = os.read(fd, 512)
                    self.assertTrue(block)
                    transcript.extend(block)
                self.assertFalse(termios.tcgetattr(fd)[3] & termios.ECHO)
                os.write(fd,field+b'\n')
            while select.select([fd], [], [], 3)[0]:
                try:
                    block = os.read(fd, 512)
                except OSError:
                    break
                if not block:
                    break
                transcript.extend(block)
            self.assertEqual(proc.wait(timeout=3),status)
            for field in fields[1:]:
                self.assertFalse(field in transcript)
        finally:
            os.close(fd)
            if proc.poll() is None:
                proc.kill()
                proc.wait()

    def test_enrollment(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root/'ZERO').mkdir()
            (root/'ZERO/q9boot').touch()
            (root/'q9zero.img').touch()
            path = root / wifi_profile.RELATIVE
            args = [b'SAVE',b'fixture-only',b'dummy-test-phrase']
            self.run_prompt(root,[b''],0)
            self.run_prompt(root,args+[b'mismatch'],2)
            self.assertFalse(path.exists())
            self.run_prompt(root,args+[args[2]],0)
            self.run_prompt(root,[],3)
            self.assertTrue(path.read_bytes()==wifi_profile.encode(*args[1:]))

if __name__=='__main__':
    unittest.main()
