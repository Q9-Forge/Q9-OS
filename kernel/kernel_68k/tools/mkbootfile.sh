#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         mkbootfile.sh
#
# Description:  Builds a boot file from the own kernel plus the modules of a reference boot file
#               and writes it into a test image. The reference modules are taken LINEARLY from
#               the reference boot file (never copied one by one: the boot file is fragmented in
#               the image, but the boot loader reads it linearly). The write uses the extended boot
#               mode ("os9 gen -e -b="), which puts the file descriptor of the boot file into the
#               boot sector and so also allows large or fragmented boot files. The module order of
#               the reference is kept; only the kernel is replaced and own modules are appended
#               (a changed order moves every load address).
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: tools/mkbootfile.sh [--disk] [--config <file>] <reference boot file> <target image>
#   --disk              adds the modules of Q9_DISK_MODULES and Q9_BOOT_MODULES; modules already
#                       in the reference (same module name) are not appended twice
#   --config <file>     shell file sourced first (e.g. tools/boot_modules_68k.conf)
# Environment:
#   Q9M_BUILD_DIR       kernel build directory (default: ../build)
#   Q9_REPLACE_MODULES  module files that replace the reference module of the same name in place
#   Q9_BOOT_MODULES     further boot modules such as trap libraries, without duplicates
#   OS9                 the os9 image tool (default: $MWOS/tools/macos/bin/os9)
#--------------------------------------------------------------------------------------------------
set -e

WITH_DISK=0
CONFIG=""
while [ "$#" -gt 0 ]; do
    case "$1" in
        --disk) WITH_DISK=1; shift ;;
        --config)
            [ "$#" -ge 2 ] || { echo "--config needs a file" >&2; exit 1; }
            CONFIG="$2"; shift 2 ;;
        --) shift; break ;;
        *) break ;;
    esac
done
REF="$1"; IMG="$2"
if [ -z "$REF" ] || [ -z "$IMG" ]; then
    echo "Usage: $0 [--disk] [--config <file>] <reference boot file> <target image>" >&2
    exit 1
fi

KDIR=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${Q9M_BUILD_DIR:-"$KDIR/build"}
if [ ! -f "$BUILD/q9kernel" ]; then
    echo "kernel build missing: $BUILD/q9kernel" >&2
    exit 1
fi
OS9=${OS9:-${MWOS:-/Volumes/SSD1TB/projects/MWOS}/tools/macos/bin/os9}
if [ -n "$CONFIG" ]; then
    [ -f "$CONFIG" ] || { echo "boot configuration missing: $CONFIG" >&2; exit 1; }
    # shellcheck disable=SC1090
    . "$CONFIG"
fi
OUT=$(mktemp -t q9boot)

# The reference boot file starts with kernel, init and forkchild. The limits are read from the
# module size fields; fixed offsets broke silently whenever the kernel grew.
python3 - "$REF" "$BUILD" "$OUT" "$WITH_DISK" <<'PY'
import os
import struct
import sys

ref, build, out, withdisk = sys.argv[1:5]
d = open(ref, 'rb').read()


def name_at(blob, off):
    """Module name of the module at off (lower case)."""
    noff = struct.unpack('>I', blob[off + 0x0c:off + 0x10])[0]
    end = blob.find(b'\0', off + noff)
    if end < 0:
        raise SystemExit('reference boot file: unterminated module name at 0x%x' % off)
    return blob[off + noff:end].decode('ascii', 'replace').lower()


def module_size(offset):
    """Checked module size of the reference module at offset."""
    if offset + 8 > len(d) or d[offset:offset + 2] != b'\x4a\xfc':
        raise SystemExit('reference boot file: invalid module start at 0x%x' % offset)
    size = struct.unpack('>I', d[offset + 4:offset + 8])[0]
    if size < 16 or offset + size > len(d):
        raise SystemExit('reference boot file: invalid module size 0x%x at 0x%x' % (size, offset))
    return size


# Q9_REPLACE_MODULES: module files that replace the reference module of the same name in place.
repl = {}
for f in os.environ.get('Q9_REPLACE_MODULES', '').split():
    m = open(f, 'rb').read()
    if m[:2] != b'\x4a\xfc':
        raise SystemExit('Q9_REPLACE_MODULES: not a module: %s' % f)
    repl[name_at(m, 0)] = m
if repl:
    parts, off, done = [], 0, set()
    while off + 8 <= len(d) and d[off:off + 2] == b'\x4a\xfc':
        size = struct.unpack('>I', d[off + 4:off + 8])[0]
        name = name_at(d, off)
        parts.append(repl[name] if name in repl else d[off:off + size])
        if name in repl:
            done.add(name)
            print('replaced: %s (%d -> %d bytes)' % (name, size, len(repl[name])))
        off += size
    missing = set(repl) - done
    if missing:
        raise SystemExit('Q9_REPLACE_MODULES: not in the reference: %s' % ', '.join(sorted(missing)))
    d = b''.join(parts) + d[off:]

kernel_size = module_size(0)
init_size = module_size(kernel_size)
fork_offset = kernel_size + init_size
fork_size = module_size(fork_offset)
tail_start = fork_offset + fork_size
parts = [open(os.path.join(build, 'q9kernel'), 'rb').read(), d[kernel_size:tail_start]]
hello = os.path.join(build, 'hellosvc')
if os.path.exists(hello):
    parts.append(open(hello, 'rb').read())
parts.append(d[tail_start:])

if withdisk == '1':
    extra = (os.environ.get('Q9_DISK_MODULES', '') + ' ' + os.environ.get('Q9_BOOT_MODULES', '')).split()
    present, offset = set(), 0
    while offset < len(d) and d[offset:offset + 2] == b'\x4a\xfc':
        present.add(name_at(d, offset))
        offset += module_size(offset)
    for f in extra:
        module = open(f, 'rb').read()
        name = name_at(module, 0) if len(module) >= 0x10 and module[:2] == b'\x4a\xfc' else None
        if name is None or name not in present:
            parts.append(module)
            if name is not None:
                present.add(name)
open(out, 'wb').write(b''.join(parts))
print('reference limits: kernel=0x%x init=0x%x forkchild=0x%x tail=0x%x' %
      (kernel_size, init_size, fork_size, tail_start))
print('boot file:', sum(len(p) for p in parts), 'bytes')
PY

"$OS9" gen -e -b="$OUT" "$IMG" | head -1
rm -f "$OUT"
