"""Installer tests use temporary files and synthetic disk metadata only."""
import gzip
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import install


class MediaTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folder = Path(self.tmp.name)
        self.image = bytes(510)+b'\x55\xaa'+bytes(2**20)
        self.device = '/dev/disk42'
        self.info = dict(DeviceNode=self.device, Whole=True, Internal=False,
                         Removable=True, VirtualOrPhysical='Physical', Writable=True,
                         TotalSize=2**26, DeviceBlockSize=512, MediaName='Test',
                         DeviceTreePath='TestPort')

    def test_image(self):
        artifact = self.folder/'q9-test.img.gz'
        artifact.write_bytes(gzip.compress(self.image))
        report = self.folder/'q9-test.json'
        report.write_text(json.dumps(dict(target='x86',artifact=artifact.name,
            sha256=install.digest(artifact.read_bytes()),raw_bytes=len(self.image))))
        (self.folder/'SHA256SUMS').write_text(''.join(
            f'{install.digest(f.read_bytes())}  {f.name}\n' for f in (artifact,report)))
        name, data = install.verified(self.folder,'x86')
        output = self.folder/'test.img'
        install.prepare(name,data,output)
        self.assertEqual(output.read_bytes(), self.image)
        with self.assertRaises(FileExistsError):
            install.prepare(name,data,output)
        artifact.write_bytes(b'bad image')
        with self.assertRaises(ValueError):
            install.verified(self.folder,'x86')

    def test_device_restrictions(self):
        install.identity(self.info,self.device,len(self.image))
        for field,value in dict(Whole=False, Internal=True, Removable=False, Writable=False,
                                TotalSize=512, VirtualOrPhysical='Virtual', DeviceNode='/dev/disk1',
                                DeviceBlockSize=4096,DeviceTreePath='').items():
            with self.subTest(field=field), self.assertRaises(ValueError):
                install.identity({**self.info,field:value},self.device,len(self.image))

    def test_cancel_and_replacement(self):
        first = install.plistlib.dumps(self.info)
        other = install.plistlib.dumps(dict(self.info, MediaName='Changed'))
        with patch.object(install.sys,'platform','darwin'), patch.object(install.sys.stdin,'isatty',return_value=True), \
             patch.object(install,'diskutil',side_effect=[first,first,other]) as disk, \
             patch('builtins.input',side_effect=['','ERASE '+self.device]), patch('builtins.open') as opened:
            for message in ['Cancelled','Disk changed']:
                with self.assertRaisesRegex(ValueError,message):
                    install.flash(self.device,self.image)
            opened.assert_not_called()
            self.assertTrue(all(c.args[0]=='info' for c in disk.call_args_list))


if __name__ == '__main__':
    unittest.main()
