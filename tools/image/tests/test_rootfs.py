"""Exercise both native disk installation profiles without a running guest."""
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'common'))
import rootfs


class RootFiles(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.build = Path(tmp.name) / 'build'
        self.share = Path(tmp.name) / 'share'
        modules = self.build / 'modules'
        modules.mkdir(parents=True)
        for name in ('echo', 'dir'):
            (modules / (name + '.mod')).write_bytes(name.encode())

    def test_managed_install_preserves_local_files(self):
        rootfs.stage(self.build, ('echo', 'dir'))
        rootfs.install(self.build, self.share, track_commands=True)
        target = self.share / 'DD/CMDS'
        (target / 'custom').write_bytes(b'local')
        rootfs.stage(self.build, ('dir',))
        rootfs.install(self.build, self.share, track_commands=True)
        self.assertFalse((self.build / 'rootfs/DD/CMDS/echo').exists())
        self.assertFalse((target / 'echo').exists())
        self.assertEqual((target / 'custom').read_bytes(), b'local')
        self.assertEqual((target / 'dir').read_bytes(), b'dir')
        self.assertTrue((target / 'dir').stat().st_mode & 0o111)

    def test_procedures_and_commands(self):
        rootfs.stage(self.build, ['echo'], {'demo': b'echo demo\r'})
        rootfs.install(self.build, self.share, scripts=True)
        self.assertEqual((self.share / 'DD/SCRIPTS/demo').read_bytes(), b'echo demo\r')
        self.assertFalse((self.share / 'DD/CMDS/demo').exists())
        with self.assertRaises(ValueError):
            rootfs.stage(self.build, ['echo'], {'echo': b''})

    def test_invalid_manifest_cannot_remove_parent_files(self):
        rootfs.stage(self.build, ['dir'])
        self.share.mkdir()
        (self.share / '.q9-commands.json').write_text('["../startup"]')
        (self.share / 'DD').mkdir()
        startup = self.share / 'DD/startup'
        startup.write_bytes(b'custom')
        with self.assertRaises(ValueError):
            rootfs.install(self.build, self.share, track_commands=True)
        self.assertEqual(startup.read_bytes(), b'custom')


if __name__ == '__main__':
    unittest.main()
