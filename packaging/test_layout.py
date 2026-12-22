"""Exercise distribution contracts without cross-compiling a port."""
import unittest

from inventory import TARGETS, expand, resolve, startup_loads
from release import validate_layout, validate_commands


class LayoutTest(unittest.TestCase):
    def test_boot_and_disk_are_disjoint(self):
        for target, spec in TARGETS.items():
            with self.subTest(target=target):
                bom = resolve(target)
                files = bom['files']
                self.assertEqual(len(files), len(set(map(str.lower, files))))
                self.assertIn(spec['startup'], (None, 'startup'))
                if spec['startup']:
                    self.assertIn('startup', files)
                    self.assertIn('CMDS/q9sh', files)
                for path in files:
                    if path.startswith(('CMDS/', 'MODULES/')):
                        self.assertNotIn(path.split('/')[1], bom['resident'])

    def test_base_upgrade_keeps_ssh_terminal_driver(self):
        base = resolve('x86-64-disk')
        secure = resolve('x86-64-disk', ssh=True)
        self.assertEqual(base['resident'], secure['resident'])
        self.assertEqual(base['resident'].count('sctty'), 1)
        self.assertNotIn('CMDS/q9ssh', base['files'])
        self.assertIn('CMDS/q9ssh', secure['files'])

    def test_commands(self):
        validate_commands({'CMDS/foo': b'Usage: foo', 'CMDS/bar': b'Syntax: bar', 'SYS/foo.old': b''})
        for path, data in [('CMDS/foo', b''), ('cmds/foo.OLD', b'Usage: foo'),
                           ('CMDS/bar.new', b'Syntax: bar')]:
            with self.subTest(path=path), self.assertRaises(ValueError):
                validate_commands({path: data})

    def test_recovery(self):
        zero = resolve('pizero')
        recovery = expand('pizero', 'recovery')
        self.assertIn('q9sh', recovery)
        self.assertTrue(set(recovery).isdisjoint(zero['resident']))
        self.assertNotIn(b'/netip', startup_loads(zero))
        self.assertIn(b'/pty0', startup_loads(zero))

    def test_pc_release_rejects_incomplete_startup_and_misplaced_files(self):
        bom = resolve('x86')
        files = dict.fromkeys(bom['files'], b'Usage: test')
        for name in TARGETS['x86']['live_exclude']:
            del files[name]
        with self.assertRaises(ValueError):
            validate_layout(bom, files, 'standard')
        files['startup'] = startup_loads(bom)
        validate_layout(bom, files, 'standard')
        files['CMDS/sndmix'] = files.pop('MODULES/sndmix')
        with self.assertRaises(ValueError):
            validate_layout(bom, files, 'standard')


if __name__ == '__main__':
    unittest.main()
