"""Distribution invariants shared by the graphical targets."""
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

image = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(image/'common'))
from procedures import WINDOW_SCRIPTS, startup, window_package


class Procedures(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.fonts = Path(directory.name)
        self.console = self.fonts/'console.fnt'
        shutil.copyfile(image.parents[1]/'driver/video/winman/fonts/console.fnt', self.console)

    def test_inventory(self):
        fonts, scripts = window_package(self.fonts, ())
        self.assertEqual(fonts, [self.console])
        self.assertEqual(set(scripts), {'fconsole'} | {p.name for p in WINDOW_SCRIPTS.glob('w*')})
        self.assertIn(b'<>/w\r', scripts['wwild'])
        for data in [startup(), *scripts.values()]:
            self.assertTrue(data.endswith(b'\r'))
            self.assertNotIn(b'\n', data)

    def test_collisions(self):
        with self.assertRaisesRegex(ValueError, 'share a name'):
            window_package(self.fonts, ['wgrid'])
        shutil.copyfile(self.console, self.fonts/'other.fnt')
        with self.assertRaisesRegex(ValueError, 'Duplicate GP group'):
            window_package(self.fonts, ())

    def test_font_must_only_load(self):
        data = self.console.read_bytes()
        for invalid in (data[:-1], data + b'\x1b\x3a\x01\x00'):
            self.console.write_bytes(invalid)
            with self.assertRaises(ValueError):
                window_package(self.fonts, ())

    def test_startup_requires_cr(self):
        with self.assertRaises(ValueError):
            startup(after=b'date\n')


if __name__ == '__main__':
    unittest.main()
