"""Profile, staging and transfer invariants for both graphical distributions."""
from pathlib import Path
import sys
import tempfile
import unittest

image = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(image/'common'), str(image/'x86')]
from distribution import APPLICATIONS, PC_ONLY, commands, desktop, manifest, stage, zero_startup
from sync_dd import tree


class GraphicalDistribution(unittest.TestCase):
    def test_shared_profile(self):
        pi = commands(['list', 'newtool'], extra=('update', 'q9sh'))
        pc = commands(['list', 'newtool'], extra=PC_ONLY)
        for profile in (pi,pc):
            self.assertEqual(len(profile), len(set(profile)))
            self.assertTrue(set(APPLICATIONS) | {'newtool','ddsync','q9sh'} <= set(profile))
        self.assertNotIn('update',pc)
        self.assertNotIn('diskinfo',pi)
        shared = desktop(pi)
        custom = desktop(pc,after=b'date\r')
        self.assertEqual(custom.pop('startup'), shared.pop('startup').replace(
            b'q9sh <>>>/t0 &\r', b'date\rq9sh <>>>/t0 &\r'))
        self.assertEqual(shared,custom)
        self.assertIn('SYS/FONTS/console.fnt',shared)
        self.assertIn('SYS/CURSORS/resize.cur',shared)

    def test_wallpaper_capable_startup_runs_shared_desktop(self):
        assets = desktop(('wallpaper',))
        self.assertIn(b'wdesktop\r', assets['startup'])
        self.assertIn(b'wdesktop\r', zero_startup(('wallpaper',)))
        self.assertNotIn(b'wdesktop\r', desktop(())['startup'])
        self.assertIn(b'wallpaper /dd/IMAGES/bayou-night.jpg\r', assets['SCRIPTS/wdesktop'])
        self.assertTrue(assets['IMAGES/bayou-night.jpg'].is_file())

    def test_collisions_and_records(self):
        base = [('startup',b'echo Q9\r'), ('CMDS/test',b'module')]
        for path in ('SYS/startup','Startup','cmds/Test','SCRIPTS/TEST',
                     'GAMES/../x','SCRIPTS/bad','q9boot'):
            with self.subTest(path=path), self.assertRaises(ValueError):
                manifest(base, [(path,b'bad\n')], boot=[('q9boot',b'boot')])

    def test_restage(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            dist = out/'dist'
            source = out/'example.agi'
            source.write_bytes(b'game')
            base = [('startup',b'echo Q9\r')]
            boot = [('q9boot',b'boot'), ('SYS/q9ready',b'ready')]
            full = manifest(base, [('GAMES/demo.agi',source)], boot=boot)
            stage(dist,full,link=True)
            self.assertTrue((dist/'GAMES/demo.agi').is_symlink())
            self.assertEqual(list(dict(tree(dist)))[-2:], ['q9boot','SYS/q9ready'])
            personal = dist/'GAMES/other.agi'
            personal.write_bytes(b'keep')
            stage(dist,manifest(base,boot=boot),link=True)
            self.assertFalse((dist/'GAMES/demo.agi').is_symlink())
            self.assertEqual(source.read_bytes(),b'game')
            self.assertEqual(personal.read_bytes(),b'keep')
            self.assertEqual(dict(tree(dist)),dict(base+boot))


if __name__=='__main__':
    unittest.main()
