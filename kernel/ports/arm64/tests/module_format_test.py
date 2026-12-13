#!/usr/bin/env python3
"""Check the container against fixed CRC vectors and an independent Q9-Tools encoder."""
from pathlib import Path
import os
import struct
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'tools'))
from q9build.module_format import crc24, seal

assert crc24(b'123456789') ^ 0xffffff == 0x200fa5
# Published OS-9 codeword, including stored CRC (not produced by our encoder).
codeword = bytes.fromhex('87CD0020000D118108001500FA556E4D6F756EF401113F21265F103F06782872')
assert crc24(codeword) == 0x800fe3
out = root/'build/format-test'
out.mkdir(parents=True, exist_ok=True)
source = out/'check.c'
source.write_text(r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "module_format.h"
#include "q9_module_file.h"
int main(int argc, char **argv) {
    const unsigned char vector[] = "123456789";
    if ((q9_crc24_update(vector, 9, Q9_CRC24_START) ^ 0xffffff) != 0x200fa5) return 1;
    for (int i = 1; i < argc; i++) {
        FILE *file = fopen(argv[i], "rb");
        if (!file || fseek(file, 0, SEEK_END)) return 2;
        long size = ftell(file); rewind(file);
        if (size < 92) return 3;
        unsigned char *data = malloc((size_t)size), *original = malloc((size_t)size);
        if (!data || !original || fread(data, 1, (size_t)size, file) != (size_t)size) return 4;
        fclose(file);
        if (!q9a_module_integrity(data, (size_t)size)) return 5;
        memcpy(original, data, (size_t)size);
        if (q9_mbyteorder(data) != 1 || q9_mget32(data + 4, 1) != (unsigned long)size) return 6;
        q9_mput32(data + 4, (unsigned long)size, 1);
        if (q9_msetcrc(data, (unsigned long)size, 1) || memcmp(data, original, (size_t)size)) return 7;
        /* A correctly sealed former x86 sync must still be rejected. */
        data[0] = 0xfc; data[1] = 0x4a;
        if (q9_msetcrc(data, (unsigned long)size, 1) || q9a_module_integrity(data, (size_t)size)) return 9;
        memcpy(data, original, (size_t)size);
        data[8] ^= 1;
        if (q9a_module_integrity(data, (size_t)size)) return 8;
        free(data); free(original);
    }
    return 0;
}
''')
cc = os.environ.get('Q9A_HOST_CC') or (subprocess.check_output(['xcrun', '--find', 'clang'], text=True).strip() if sys.platform == 'darwin' else 'cc')
tools = Path(os.environ.get('Q9_TOOLS_ROOT', root.parents[3]/'Q9-Tools'))
subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'),
                '-I'+str(tools/'include'), str(source), '-o', str(out/'check')], check=True)
modules = [root/'build/kernel.mod', *sorted((root/'build/modules').glob('*.mod'))]
for module in modules:
    image = module.read_bytes()
    name_offset = struct.unpack_from('<I', image, 12)[0]
    module_name = image[name_offset:].split(b'\0', 1)[0]
    assert module_name and module_name == module_name.lower(), module
    assert image[:4] == bytes.fromhex('79ff0200'), module
    assert len(image) % 16 == 0 and struct.unpack_from('<I', image, 4)[0] == len(image), module
    assert image[0x18:0x24] == bytes(12), module  # needs/share/symbol retain standard meanings
    assert image[0x4c:0x56] == bytes(10), module  # ident and reserved bytes
    assert seal(image) == image, module
subprocess.run([str(out/'check'), *map(str, modules)], check=True)
print(f'PASS CRC vectors, common-header fields, C validation and Q9-Tools parity/CRC agreement ({len(modules)} modules)')
