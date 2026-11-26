#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         mkdesc.py
#
# Description:  Builds an RBF device descriptor module for the Q9 68k system without an
#               assembler: module header with parity and 24-bit CRC, path descriptor options
#               (descriptor offset $48) and the constant block of the driver (DevCon field).
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
# 26-11-26| 0.11| Even module size (CRC included)                                          | cla
#---------+-----+--------------------------------------------------------------------------+------
"""
mkdesc.py -- builds an RBF device descriptor module for the Q9 68k system.

Usage:  mkdesc.py name driver [option=value ...] -o file
Options (defaults in brackets):
  port=0xFFFFE000  vector=0  irqlvl=0  prior=0  mode=0xB7
  drv=0  stp=2  typ=0x80  dns=0  cyl=0  sid=0  vfy=0  sct=0  t0s=0  sas=0
  ilv=0  tfm=0  ssize=512  cntl=3  trys=0  lsnoffs=0  totcyls=0  maxcnt=0xFFFF
  devcon=HEX   constant block for the driver (hex bytes, no spaces)
  fmgr=RBF
"""
import struct
import sys

OPT_SIZE = 0x34  # size of the option table (up to $B3), as in the existing descriptors


#--------------------------------------------------------------------------------------------------
# Function:     q9_crc
# Description:  24-bit module CRC over the module without its last three bytes.
# Parameter:    data                             bytes
# Return:       int                              CRC value to store at the end of the module
#--------------------------------------------------------------------------------------------------
def q9_crc(data):
    crc = 0xFFFFFF
    for b in data:
        crc ^= b << 16
        for _ in range(8):
            crc <<= 1
            if crc & 0x1000000:
                crc ^= 0x1800063
    return (crc & 0xFFFFFF) ^ 0xFFFFFF


#--------------------------------------------------------------------------------------------------
# Function:     build
# Description:  Assembles the descriptor module: header, device fields, option table, then the
#               strings (file manager, constants, driver, name) at even offsets and the CRC.
# Parameter:    name                             module name of the descriptor
#               driver                           module name of the driver
#               o                                dict of options (see module doc string)
# Return:       bytes                            complete module
#--------------------------------------------------------------------------------------------------
def build(name, driver, o):
    opt = bytearray(OPT_SIZE)
    opt[0] = 1                                   # device class RBF
    opt[1] = o["drv"]
    opt[2] = o["stp"]
    opt[3] = o["typ"]
    opt[4] = o["dns"]
    struct.pack_into(">H", opt, 0x06, o["cyl"])
    opt[0x08] = o["sid"]
    opt[0x09] = o["vfy"]
    struct.pack_into(">H", opt, 0x0A, o["sct"])
    struct.pack_into(">H", opt, 0x0C, o["t0s"])
    struct.pack_into(">H", opt, 0x0E, o["sas"])
    opt[0x10] = o["ilv"]
    opt[0x11] = o["tfm"]
    struct.pack_into(">H", opt, 0x14, o["ssize"])
    struct.pack_into(">H", opt, 0x16, o["cntl"])
    opt[0x18] = o["trys"]
    struct.pack_into(">I", opt, 0x20, o["lsnoffs"])
    struct.pack_into(">H", opt, 0x24, o["totcyls"])
    struct.pack_into(">I", opt, 0x2C, o["maxcnt"])

    fixed = 0x48 + OPT_SIZE                      # header $30 + device fields + options
    pos = fixed
    fmgr_off = pos
    tail = o["fmgr"].encode() + b"\0"
    pos += len(tail)
    if pos & 1:
        tail += b"\0"
        pos += 1
    devcon_off = pos
    tail += o["devcon"]
    pos += len(o["devcon"])
    pdev_off = pos
    tail += driver.encode() + b"\0"
    pos += len(driver) + 1
    if pos & 1:
        tail += b"\0"
        pos += 1
    name_off = pos
    tail += name.encode() + b"\0"
    pos += len(name) + 1
    if pos & 1:
        tail += b"\0"
        pos += 1
    if (pos + 3) & 1:                    # even module size, or the next module in a boot
        tail += b"\0"                    # file starts on an odd address
        pos += 1
    size = pos + 3
    tail += b"\0\0\0"
    if len(tail) + fixed != size:
        raise SystemExit("internal error: length calculation")

    m = bytearray(fixed)
    struct.pack_into(">HHI", m, 0, 0x4AFC, 1, size)           # sync, revision, size
    struct.pack_into(">I", m, 0x0C, name_off)                 # name offset
    struct.pack_into(">H", m, 0x10, 0x0555)                   # access permissions
    m[0x12] = 0x0F                                            # type: device descriptor
    m[0x13] = 0x00                                            # language
    m[0x14] = 0x80                                            # attributes: re-entrant
    m[0x15] = 0x00                                            # revision
    struct.pack_into(">H", m, 0x16, o["edition"])             # edition
    struct.pack_into(">I", m, 0x30, o["port"])                # port address
    m[0x34] = o["vector"]
    m[0x35] = o["irqlvl"]
    m[0x36] = o["prior"]
    m[0x37] = o["mode"]
    struct.pack_into(">HHH", m, 0x38, fmgr_off, pdev_off, devcon_off)
    struct.pack_into(">H", m, 0x46, OPT_SIZE)                 # size of the option table
    m[0x48:0x48 + OPT_SIZE] = opt
    par = 0
    for i in range(0, 0x2E, 2):
        par ^= (m[i] << 8) | m[i + 1]
    struct.pack_into(">H", m, 0x2E, par ^ 0xFFFF)             # header parity
    mod = bytearray(m + tail)
    crc = q9_crc(mod[:size - 3])
    mod[size - 3:size] = struct.pack(">I", crc)[1:]
    return bytes(mod)


#--------------------------------------------------------------------------------------------------
# Function:     main
# Description:  Parses the command line and writes the module.
# Parameter:    none (sys.argv)
# Return:       None
#--------------------------------------------------------------------------------------------------
def main():
    a = sys.argv[1:]
    out = None
    if "-o" in a:
        i = a.index("-o")
        out = a[i + 1]
        del a[i:i + 2]
    if len(a) < 2 or out is None:
        raise SystemExit(__doc__)
    o = dict(port=0xFFFFE000, vector=0, irqlvl=0, prior=0, mode=0xB7, drv=0, stp=2,
             typ=0x80, dns=0, cyl=0, sid=0, vfy=0, sct=0, t0s=0, sas=0, ilv=0, tfm=0,
             ssize=512, cntl=3, trys=0, lsnoffs=0, totcyls=0, maxcnt=0xFFFF, edition=1,
             devcon=b"\0\0\0\0", fmgr="RBF")
    for kv in a[2:]:
        k, v = kv.split("=", 1)
        if k == "devcon":
            o[k] = bytes.fromhex(v)
        elif k == "fmgr":
            o[k] = v
        else:
            o[k] = int(v, 0)
    with open(out, "wb") as f:
        f.write(build(a[0], a[1], o))


if __name__ == "__main__":
    main()
