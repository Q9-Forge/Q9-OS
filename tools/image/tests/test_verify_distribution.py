"""Distribution regressions without a cross compiler or copyrighted game data."""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'common'))
import verify_distribution as verify
from q9build.module_format import seal


def program(target, name):
    image = bytearray(128)
    struct.pack_into('<HH4x4xI2xH', image, 0, verify.SYNC[target], verify.FORMAT_REVISION, 88, 0x101)
    image[88:88+len(name)] = name.encode()
    return bytes(seal(image))


class DistributionChecks(unittest.TestCase):
    def test_platform_module_identity(self):
        binary = program('pc', 'mdir')
        verify.check_command('pc', 'mdir', binary)
        for target, name, data in [('pi400','mdir',binary), ('pc','mfree',binary),
                                    ('pc','mdir',binary[:-1]+bytes([binary[-1]^1])),
                                    ('pc','mdir',b'')]:
            with self.subTest(target=target,name=name), self.assertRaisesRegex(ValueError,'CMDS/'):
                verify.check_command(target,name,data)

    def test_sd_build(self):
        names = verify.commands(verify.catalog(native=True),extra=verify.PI_EXTRAS)
        files = {'CMDS/'+name:program('pi400',name) for name in names}
        files.update({k:v.read_bytes() if isinstance(v,Path) else v
                      for k,v in verify.desktop(names,after=verify.PI_STARTUP).items()})
        files.update({'q9boot':b'kernel','q9pi400.img':b'bootstrap'})
        with redirect_stdout(StringIO()):
            verify.verify('pi400',files.items())
        for path, replacement in [('CMDS/mdir',None), ('CMDS/q9format',b'unexpected'),
                                  ('SYS/FONTS/console.fnt',b'wrong font'),
                                  ('SYS/CURSORS/arrow.cur',None), ('startup',b'echo changed\r'),
                                  ('SCRIPTS/wgrid',b'wrong\r'), ('q9boot',b'')]:
            damaged = dict(files)
            if replacement is None:
                del damaged[path]
            else:
                damaged[path] = replacement
            with self.subTest(path=path),self.assertRaisesRegex(ValueError,path):
                verify.verify('pi400',damaged.items())

    def test_peer_differences(self):
        pc = {'CMDS/agi':b'pc','SCRIPTS/games':b'pc menu','GAMES/test.agi':b'game',
              'GAMES/story.z3':b'story','SCRIPTS/allgames':b'launcher'}
        pi = dict(pc, **{'CMDS/agi':b'arm','SCRIPTS/games':b'pi menu'})
        with redirect_stdout(StringIO()):
            verify.compare(pc,pi)
        for path in ('GAMES/test.agi','GAMES/story.z3','SCRIPTS/allgames'):
            with self.subTest(path=path),self.assertRaisesRegex(ValueError,path):
                verify.compare(pc,{**pi,path:b'changed'})
        del pi['GAMES/test.agi']
        with self.assertRaisesRegex(ValueError,'GAMES/test.agi'):
            verify.compare(pc,pi)

    def test_zero_uses_shared_catalog_and_requires_complete_ssh(self):
        target = 'pizero'
        common = verify.expand(target, 'commands', tools=verify.zero_catalog())
        ssh = verify.expand(target, 'optional_commands')
        modules = verify.expand(target, 'modules')
        entropy = verify.expand(target, 'optional_ssh_modules')
        files = {'CMDS/'+name: program(target, name) for name in common}
        files.update({path: source.read_bytes() if isinstance(source, Path) else source
                      for path, source in verify.desktop(common).items()})
        files.update({'MODULES/'+name: b'module' for name in modules})
        files.update({'startup': verify.zero_startup(common), 'q9boot': b'kernel', 'q9zero.img': b'loader'})
        with redirect_stdout(StringIO()):
            verify.verify(target, files.items())
            files.update({'CMDS/'+name: program(target, name) for name in ssh})
            files.update({'MODULES/'+name: b'module' for name in entropy})
            verify.verify(target, files.items())
        del files['CMDS/scp']
        with self.assertRaisesRegex(ValueError, 'CMDS/scp'):
            verify.verify(target, files.items())
        files['CMDS/scp'] = program('pi400', 'scp')
        with self.assertRaisesRegex(ValueError, 'CMDS/scp'):
            verify.verify(target, files.items())

    def test_peer_failure_reaches_builder(self):
        with patch.dict(verify.os.environ, {'Q9_PEER_DISTRIBUTION':'other.zip'}), \
             patch.object(verify,'verify',return_value={'GAMES/title.agi':b'one'}), \
             patch.object(verify,'verify_pi',return_value={'GAMES/title.agi':b'two'}):
            with self.assertRaisesRegex(ValueError,'title.agi'):
                verify.verify_collection('pc',[],[])


if __name__ == '__main__':
    unittest.main()
