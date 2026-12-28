"""Package the optional IDF radio worker with the Q9 application core."""
import os
from pathlib import Path
import subprocess
import sys

from flash_layout import VOLUME_OFFSET


def combine(out, prefix, disk):
    src = Path(__file__).resolve().parents[3] / 'driver/network/esp32/tests/live'
    target = out / 'idf-radio'
    kernel = out / 'kernel.elf'
    loader = out / 'loader.raw'
    subprocess.run([prefix+'objcopy', '--only-section=.iram', '-O', 'binary',
                    kernel, loader], check=True)
    code = loader.read_bytes()
    loader.write_bytes(code + bytes(-len(code) % 4))
    symbols = subprocess.check_output([prefix+'nm',kernel],text=True)
    entry = next(int(line.split()[0],16) for line in symbols.splitlines()
                 if line.endswith(' _start'))
    if not 0x40090000 <= entry < 0x40090000+len(code) <= 0x40094000:
        raise ValueError('Invalid Q9 radio loader address')
    env = dict(os.environ, Q9_LOADER=str(loader), Q9_ENTRY=hex(entry),
               IDF_COMPONENT_MANAGER='0')
    subprocess.run(['cmake','-G','Ninja','-S',src,'-B',target,
                    '-DIDF_TARGET=esp32','-DQ9_EMULATOR=OFF',
                    '-DPYTHON='+sys.executable,'-DSDKCONFIG='+str(out/'sdkconfig.radio')],
                   check=True,env=env)
    subprocess.run(['cmake','--build',target],check=True,env=env)
    image = bytearray(b'\xff' * (4*1024*1024))
    for start,end,file in [(0x1000,0x8000,'bootloader/bootloader.bin'),
                           (0x8000,0x9000,'partition_table/partition-table.bin'),
                           (0x10000,VOLUME_OFFSET,'q9radio.bin')]:
        part=(target/file).read_bytes()
        if not part or len(part)>end-start:
            raise ValueError('Invalid size for '+file)
        image[start:start+len(part)]=part
    if len(disk)!=len(image)-VOLUME_OFFSET:
        raise ValueError('Unexpected RBF volume length')
    image[VOLUME_OFFSET:]=disk
    return image
