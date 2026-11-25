#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         extract_refmods.py
#
# Description:  Splits a reference boot file linearly into its modules and writes each one as
#               <out>/vendor_<name>.mod. Used by the probe tests to assemble their own boot chains.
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
# Usage: extract_refmods.py <reference boot file> <output directory>
#--------------------------------------------------------------------------------------------------
import struct
import sys

data = open(sys.argv[1], 'rb').read()
out = sys.argv[2]
off = 0
while off + 0x30 <= len(data):
    if data[off:off + 2] != b'\x4a\xfc':
        off += 2
        continue
    size = struct.unpack('>I', data[off + 4:off + 8])[0]
    noff = struct.unpack('>I', data[off + 12:off + 16])[0]
    name = data[off + noff:off + noff + 32].split(b'\0')[0].decode('latin1')
    open('%s/vendor_%s.mod' % (out, name), 'wb').write(data[off:off + size])
    off += size
