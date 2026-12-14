"""Check the host packers against the boot-time integrity routines."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

common = Path(__file__).resolve().parents[1] / "core"
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
from q9build.module_format import seal, seal_header, trailer, MODULE_SYNC, ARM32_MODULE_SYNC, RISCV_MODULE_SYNC

with tempfile.TemporaryDirectory() as tmp:
    out = Path(tmp)
    probe = out / 'probe.c'
    probe.write_text("""
#include <stdio.h>
#include "module_format.h"
int main(void) {
    unsigned char buffer[128];
    unsigned char *p = buffer + 1; /* Boot files can contain unaligned modules. */
    size_t n = fread(p,1,sizeof(buffer)-1,stdin);
    return q9_module_integrity(p,n,Q9X_MODULE_SYNC) + 2*q9a_module_integrity(p,n);
}
""")
    for sync in (0x4afc, 0x5854, MODULE_SYNC, ARM32_MODULE_SYNC, RISCV_MODULE_SYNC):
        cc = [os.environ.get('CC','cc'), '-std=c11', '-DQ9X_HOSTED',
              f'-DQ9X_MODULE_SYNC={sync}', '-I'+str(common), '-I'+str(common.parents[1]/'include')]
        subprocess.run([*cc, probe, '-o', out/'probe'], check=True)
        subprocess.run([*cc, common.parents[1]/'tools/q9build/modfix.c', common/'q9k_module.c', '-o', out/'fix'], check=True)
        def check(image, expected=0):
            result = subprocess.run([out/'probe'], input=image)
            assert result.returncode == expected, (hex(sync), result.returncode, expected)

        raw = bytearray(96)
        struct.pack_into('<HH', raw, 0, sync, 2)
        struct.pack_into('<I', raw, 12, 88)
        raw[88:92] = b'test'
        path = out/'module'
        path.write_bytes(raw)
        subprocess.run([out/'fix', path], check=True)
        good = seal(raw + bytes(4))
        assert good == path.read_bytes()
        check(good, 3)
        check(good[:80])
        check(good[:-1])
        odd = raw + bytes(5)
        seal_header(odd,len(odd))
        odd[-3:] = trailer(odd[:-3])
        check(odd, 1)
        for offset in (0, 2, 12, 86, 90, -4, -1):
            bad = good.copy()
            bad[offset] ^= 0x80
            if offset in (0,2,12):
                seal_header(bad,len(bad))
            if offset not in (90,-1):
                bad[-3:] = trailer(bad[:-3])
            check(bad)
        bad = good.copy()
        seal_header(bad,len(bad)+4)
        bad[-3:] = trailer(bad[:-3])
        check(bad)
print('PASS x86, Xtensa, ARM32, ARM64 and RV64 module format')
