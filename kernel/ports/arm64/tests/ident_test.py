#!/usr/bin/env python3
"""Run canonical ident with resident-reader fixtures, including corruption rejected at boot."""
from pathlib import Path
import os
import shutil
import struct
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'tools'))
from q9build.module_format import crc24

tools = Path(os.environ.get('Q9_TOOLS_ROOT', root.parents[3]/'Q9-Tools'))
out = root/'build/ident-test'
out.mkdir(parents=True, exist_ok=True)
# Only module/types headers come from the port; use the host C library for captured output.
for name in ('module.h', 'types.h'):
    shutil.copyfile(tools/'ports/common/include'/name, out/name)
(out/'reader.c').write_text(r'''
#include <stdio.h>
#include <module.h>
static FILE *input;
static uint64_t extent;
error_code q9_module_open(const char *name, uint64_t *index, uint64_t *size) {
    if (input) fclose(input);
    input = fopen(name, "rb");
    if (!input || fseek(input, 0, SEEK_END)) return 1;
    long length = ftell(input);
    if (length < 0) return 1;
    extent = (uint64_t)length; *size = extent; *index = 0; return 0;
}
error_code q9_module_read(uint64_t index, uint64_t offset, void *buffer, uint64_t size) {
    if (index || offset > extent || size > extent - offset || size > 4096 ||
        fseek(input, (long)offset, SEEK_SET)) return 1;
    return fread(buffer, 1, (size_t)size, input) == size ? 0 : 1;
}
''')
cc = os.environ.get('Q9A_HOST_CC') or (subprocess.check_output(['xcrun', '--find', 'clang'], text=True).strip() if sys.platform == 'darwin' else 'cc')
subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-D__Q9_NATIVE64__=1',
    '-I'+str(out), str(tools/'SYSTEM/ident/ident.c'), str(out/'reader.c'), '-o', str(out/'ident')], check=True)
image = (root/'build/modules/init.mod').read_bytes()
fixtures = {'good': bytearray(image), 'bad-crc': bytearray(image), 'bad-parity': bytearray(image),
            'truncated': bytearray(image[:32]), 'bad-size': bytearray(image), 'bad-name': bytearray(image)}
fixtures['bad-crc'][88] ^= 1
fixtures['bad-parity'][86] ^= 1
fixtures['bad-parity'][-3:] = (crc24(fixtures['bad-parity'][:-3]) ^ 0xffffff).to_bytes(3, 'big')
struct.pack_into('<I', fixtures['bad-size'], 4, len(image) + 16)
struct.pack_into('<I', fixtures['bad-name'], 12, len(image) - 3)
for name, data in fixtures.items():
    path = out/(name+'.mod'); path.write_bytes(data)
    result = subprocess.run([str(out/'ident'), '-m', str(path)], capture_output=True)
    output = result.stdout + result.stderr
    assert result.returncode == (0 if name == 'good' else 1), (name, output)
    if name == 'good': assert b'Good CRC' in output and b'Good parity' in output
    elif name == 'bad-crc': assert b'Bad CRC' in output and b'Good parity' in output
    elif name == 'bad-parity': assert b'Good CRC' in output and b'Bad parity' in output
    else: assert b'incomplete or invalid module' in output
    print('PASS ident '+name)
for name in ('good', 'bad-crc', 'bad-parity'):
    result = subprocess.run([str(out/'ident'), '-ms', str(out/(name+'.mod'))], capture_output=True)
    assert (not result.stdout) if name != 'bad-crc' else b' ? init' in result.stdout
    assert result.returncode == (0 if name == 'good' else 1)
result = subprocess.run([str(out/'ident'), '-mq', str(out/'good.mod'), str(out/'bad-crc.mod')], capture_output=True)
assert result.returncode == 1 and b' . init' in result.stdout and b' ? init' in result.stdout
print('PASS ident silent and quick status reporting')

# File mode must inspect every module in a raw bootfile, including later errors.
bootfile = (root/'build/q9boot').read_bytes()
names = []
offset = 0
while offset < len(bootfile):
    size = struct.unpack_from('<I', bootfile, offset + 4)[0]
    name = struct.unpack_from('<I', bootfile, offset + 12)[0]
    names.append(bootfile[offset + name:].split(b'\0', 1)[0])
    offset += size
assert offset == len(bootfile) and len(names) > 1
for label, data, expected in [('bundle', bootfile, 0),
                              ('truncated-bundle', bootfile[:-1], 1),
                              ('trailing-bytes', bootfile + b'bad', 1)]:
    path = out/(label+'.mod'); path.write_bytes(data)
    result = subprocess.run([str(out/'ident'), '-q', str(path)], capture_output=True)
    assert result.returncode == expected, (label, result.stdout, result.stderr)
    if not expected:
        lines = result.stdout.splitlines()
        assert len(lines) == len(names), result.stdout
        assert all(line.endswith(b' . ' + name) for line, name in zip(lines, names)), result.stdout
    print('PASS ident '+label)
bad = bytearray(bootfile)
second = struct.unpack_from('<I', bad, 4)[0]
bad[second + 88] ^= 1
path = out/'bad-later-crc.mod'; path.write_bytes(bad)
result = subprocess.run([str(out/'ident'), '-s', str(path)], capture_output=True)
assert result.returncode == 1 and len(result.stdout.splitlines()) == 1, result.stdout
assert result.stdout.rstrip().endswith(b' ? ' + names[1]), result.stdout
print('PASS ident later module CRC and silent scanning')

result = subprocess.run([str(out/'ident'), str(out/'bundle.mod')], capture_output=True)
assert result.returncode == 0, result.stderr
assert result.stdout.count(b'\r\rFormat:') == len(names) - 1, result.stdout
result = subprocess.run([str(out/'ident'), '-q', str(out/'bundle.mod')], capture_output=True)
assert b'\r\r' not in result.stdout, result.stdout
print('PASS ident blank line between full module reports only')
