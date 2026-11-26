#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         mkmod.py
#
# Description:  Builds configuration modules for the Q9 68k system without an assembler: the init
#               module and device descriptors for SCF (terminals) and pipes. RBF descriptors are
#               made by mkdesc.py.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-26| 0.10| Initial version in Q9-OS                                                 | cla
#---------+-----+--------------------------------------------------------------------------+------
"""
mkmod.py -- builds configuration modules for the Q9 68k system.

Usage:  mkmod.py init [key=value ...] -o file
        mkmod.py scf  name driver [key=value ...] -o file
        mkmod.py pipe name [key=value ...] -o file

Defaults are the configuration of the Q9 board (16 MB, 64 processes, ...); every field can be
set with key=value (numbers in C notation). The SCF option table is described in
manager/scf/docs/abi.md.
"""
import struct
import sys

# Module header
MOD_SYNC = 0x4AFC            # sync bytes
MOD_SYSREV = 1               # header revision
MOD_ACCESS = 0x0555          # access: read/execute for all
MOD_PARITY_END = 0x2E        # header parity covers the words before this offset
MOD_TYPE_INIT = 0x0C00       # type/language: configuration module
MOD_TYPE_DESC = 0x0F00       # type/language: device descriptor
MOD_ATTR_REENT = 0x8000      # attributes/revision: re-entrant
CRC_SIZE = 3                 # 24-bit CRC at the end of the module
CRC_INIT = 0xFFFFFF          # CRC start value
CRC_POLY = 0x1800063         # CRC polynomial with the carry bit
CRC_CARRY = 0x1000000        # bit shifted out of the 24-bit register
CRC_MASK = 0xFFFFFF          # 24-bit register

# Init module: field offsets in the fixed part
INIT_FIXED = 0xC0            # end of the fixed part; strings follow
INIT_FIELDS = (              # (offset, struct format, key)
    (0x34, ">H", "pollsz"),     # IRQ polling table size
    (0x36, ">H", "devcnt"),     # device table size
    (0x38, ">H", "procs"),      # process table size
    (0x3A, ">H", "paths"),      # path table size
    (0x48, ">H", "slice"),      # ticks per time slice
    (0x4C, ">I", "site"),       # installation site code
    (0x52, ">I", "cputyp"),     # CPU type
    (0x56, ">B", "oslvl"),      # system level
    (0x57, ">H", "osver"),      # system version
    (0x59, ">B", "osedt"),      # system edition
    (0x5C, ">H", "syspri"),     # initial system priority
    (0x5E, ">H", "minpty"),     # minimum executable priority
    (0x60, ">H", "maxage"),     # maximum age
    (0x62, ">H", "mdirsz"),     # module directory size
    (0x66, ">H", "events"),     # event table size
    (0x68, ">B", "compat"),     # compatibility flags 1
    (0x69, ">B", "compat2"),    # compatibility flags 2
    (0x6C, ">H", "irqstk"),     # IRQ stack size
    (0x6E, ">H", "coldtrys"),   # retries of the cold start
    (0x7A, ">H", "sysconf"),    # system configuration flags
    (0x7C, ">H", "f7c"),        # further configuration word (value 0x10 in use)
    (0x7E, ">H", "prcstack"),   # process descriptor stack size
)
INIT_STRINGS = (             # (offset of the string offset, key), in the order they are stored
    (0x5A, "osrev"),            # system name
    (0x50, "instal"),           # installation name
    (0x3E, "sysgo"),            # first program
    (0x3C, "sparam"),           # its parameters
    (0x40, "sysdev"),           # system device
    (0x42, "consol"),           # console device
    (0x46, "clock"),            # clock module
    (0x44, "extens"),           # extension modules
)
INIT_MEMLIST = 0x6A          # offset of the memory list
INIT_CACHELIST = 0x74        # offset of the cache list (0: none)
INIT_IOMAN = 0x76            # name of the I/O manager
INIT_PREIO = 0x78            # name of the pre-I/O module
MEM_ENTRY = 24               # memory list entry, followed by a zero entry
MEM_END = 12                 # closing zero entry
MEM_TYPE_SYSRAM = 1          # memory type: system RAM
MEM_ACCESS = 1               # access: CPU
MEM_RANGE = 8                # offset of low and high address in the entry
MEM_NAME = 16                # offset of the name offset in the entry

# Device descriptor
DESC_PORT = 0x30             # port address
DESC_VECTOR = 0x34           # IRQ vector
DESC_IRQLVL = 0x35           # IRQ level
DESC_PRIOR = 0x36            # IRQ polling priority
DESC_MODE = 0x37             # device mode
DESC_FMGR = 0x38             # name of the file manager
DESC_PDEV = 0x3A             # name of the driver
DESC_DEVCON = 0x3C           # driver constants
DESC_OPTSIZE = 0x46          # size of the option table
DESC_OPT = 0x48              # option table

SCF_OPTS = 28                # size of the SCF option table
SCF_CLASS = 0                # device class: terminal
SCF_FLAGS = ["upc", "bso", "dlo", "eko", "alf", "nul", "pau", "pag", "bsp", "del",
             "eor", "eof", "rpr", "dup", "psc", "int", "qut", "bse", "ovf"]
SCF_PAR = 20                 # option: parity
SCF_BAU = 21                 # option: baud rate code
SCF_D2P = 22                 # option: echo device (name offset)
SCF_XON = 24                 # option: XON character
SCF_XOFF = 25                # option: XOFF character
SCF_TAB = 26                 # option: tab character
SCF_TABS = 27                # option: tab width

PIPE_OPTS = 6                # size of the pipe option table
PIPE_CLASS = 2               # device class: pipe


#--------------------------------------------------------------------------------------------------
# Function:     q9_crc
# Description:  24-bit module CRC as stored (complemented).
# Parameter:    data                             bytes of the module without the CRC
# Return:       int                              CRC value
#--------------------------------------------------------------------------------------------------
def q9_crc(data):
    crc = CRC_INIT
    for b in data:
        crc ^= b << 16
        for _ in range(8):
            crc <<= 1
            if crc & CRC_CARRY:
                crc ^= CRC_POLY
    return (crc & CRC_MASK) ^ CRC_MASK


class Strings:
    """Collects zero-terminated strings behind a fixed part and returns their offsets."""

    def __init__(self, base):
        self.data = bytearray()
        self.base = base

    def add(self, s):
        """Appends a string; returns its offset in the module."""
        off = self.base + len(self.data)
        self.data += s.encode("latin1") + b"\0"
        return off

    def raw(self, b, align=2):
        """Appends raw bytes at an aligned offset; returns the offset."""
        while (self.base + len(self.data)) % align:
            self.data += b"\0"
        off = self.base + len(self.data)
        self.data += b
        return off


#--------------------------------------------------------------------------------------------------
# Function:     finish
# Description:  Puts module header, header parity and CRC around the fixed part and the strings.
#               The total size is made even, or every module after it in a boot file would start
#               on an odd address.
# Parameter:    fixed, strings                   fixed part, Strings object
#               name_off                         offset of the module name
#               tylang, attrev, edition          header fields
# Return:       bytes                            the module
#--------------------------------------------------------------------------------------------------
def finish(fixed, strings, name_off, tylang, attrev, edition):
    m = bytearray(fixed) + strings.data
    if (len(m) + CRC_SIZE) & 1:
        m += b"\0"
    size = len(m) + CRC_SIZE
    struct.pack_into(">HHI", m, 0, MOD_SYNC, MOD_SYSREV, size)
    struct.pack_into(">I", m, 0x0C, name_off)
    struct.pack_into(">H", m, 0x10, MOD_ACCESS)
    struct.pack_into(">HH", m, 0x12, tylang, attrev)
    struct.pack_into(">H", m, 0x16, edition)
    par = 0
    for i in range(0, MOD_PARITY_END, 2):
        par ^= (m[i] << 8) | m[i + 1]
    struct.pack_into(">H", m, MOD_PARITY_END, par ^ 0xFFFF)
    m += bytes(CRC_SIZE)
    m[size - CRC_SIZE:size] = struct.pack(">I", q9_crc(m[:size - CRC_SIZE]))[1:]
    return bytes(m)


#--------------------------------------------------------------------------------------------------
# Function:     build_init
# Description:  Init module: system limits, first program, devices, memory list. The fixed part
#               reaches to INIT_FIXED; the fields up to there are configuration values, so strings
#               must not start earlier.
# Parameter:    o                                dict of the field values
# Return:       bytes                            the module
#--------------------------------------------------------------------------------------------------
def build_init(o):
    fixed = bytearray(INIT_FIXED)
    st = Strings(len(fixed))
    for off, fmt, key in INIT_FIELDS:
        struct.pack_into(fmt, fixed, off, o[key])
    for off, key in INIT_STRINGS:
        struct.pack_into(">H", fixed, off, st.add(o[key]))
    # memory list: one area of system RAM, closed by a zero entry
    mem = bytearray(MEM_ENTRY + MEM_END)
    struct.pack_into(">HHHH", mem, 0, MEM_TYPE_SYSRAM, o["mempri"], MEM_ACCESS, o["memblk"])
    struct.pack_into(">II", mem, MEM_RANGE, o["memlo"], o["memhi"])
    ml = st.raw(bytes(mem))
    name = st.add(o["memname"])
    struct.pack_into(">H", st.data, ml - st.base + MEM_NAME, name)
    struct.pack_into(">H", fixed, INIT_MEMLIST, ml)
    struct.pack_into(">H", fixed, INIT_CACHELIST, 0)
    struct.pack_into(">H", fixed, INIT_IOMAN, st.add(o["ioman"]))
    struct.pack_into(">H", fixed, INIT_PREIO, st.add(o["preio"]))
    name_off = st.add("init")
    return finish(fixed, st, name_off, MOD_TYPE_INIT, MOD_ATTR_REENT, o["edition"])


#--------------------------------------------------------------------------------------------------
# Function:     build_scf
# Description:  SCF device descriptor (terminal).
# Parameter:    name, driver                     descriptor and driver module names
#               o                                dict of the field values
# Return:       bytes                            the module
#--------------------------------------------------------------------------------------------------
def build_scf(name, driver, o):
    fixed = bytearray(DESC_OPT + SCF_OPTS)
    st = Strings(len(fixed))
    struct.pack_into(">I", fixed, DESC_PORT, o["port"])
    fixed[DESC_VECTOR] = o["vector"]
    fixed[DESC_IRQLVL] = o["irqlvl"]
    fixed[DESC_PRIOR] = o["prior"]
    fixed[DESC_MODE] = o["mode"]
    struct.pack_into(">H", fixed, DESC_OPTSIZE, SCF_OPTS)
    fixed[DESC_OPT] = SCF_CLASS
    for i, k in enumerate(SCF_FLAGS):
        fixed[DESC_OPT + 1 + i] = o[k]
    fixed[DESC_OPT + SCF_PAR] = o["par"]
    fixed[DESC_OPT + SCF_BAU] = o["bau"]
    fixed[DESC_OPT + SCF_XON] = o["xon"]
    fixed[DESC_OPT + SCF_XOFF] = o["xoff"]
    fixed[DESC_OPT + SCF_TAB] = o["tab"]
    fixed[DESC_OPT + SCF_TABS] = o["tabs"]
    struct.pack_into(">H", fixed, DESC_FMGR, st.add(o["fmgr"]))
    struct.pack_into(">H", fixed, DESC_PDEV, st.add(driver))
    struct.pack_into(">H", fixed, DESC_DEVCON, st.raw(b"\0\0"))   # no driver constants
    name_off = st.add(name)
    struct.pack_into(">H", fixed, DESC_OPT + SCF_D2P, o.get("echo_off", name_off))
    return finish(fixed, st, name_off, MOD_TYPE_DESC, MOD_ATTR_REENT, o["edition"])


#--------------------------------------------------------------------------------------------------
# Function:     build_pipe
# Description:  Pipe device descriptor (pipeman with the null driver).
# Parameter:    name                             descriptor name
#               o                                dict of the field values
# Return:       bytes                            the module
#--------------------------------------------------------------------------------------------------
def build_pipe(name, o):
    fixed = bytearray(DESC_OPT + PIPE_OPTS)
    st = Strings(len(fixed))
    fixed[DESC_MODE] = o["mode"]
    struct.pack_into(">H", fixed, DESC_OPTSIZE, PIPE_OPTS)
    fixed[DESC_OPT] = PIPE_CLASS
    struct.pack_into(">H", fixed, DESC_FMGR, st.add(o["fmgr"]))
    struct.pack_into(">H", fixed, DESC_PDEV, st.add(o["driver"]))
    name_off = st.add(name)
    return finish(fixed, st, name_off, MOD_TYPE_DESC, MOD_ATTR_REENT, o["edition"])


INIT_DEFAULTS = dict(pollsz=32, devcnt=32, procs=64, paths=64, slice=2, site=0,
                     cputyp=68030, oslvl=1, osver=0x0302, osedt=0, syspri=128,
                     minpty=0, maxage=0, mdirsz=64, events=32, compat=0, compat2=3,
                     irqstk=0x400, coldtrys=0, sysconf=0, f7c=0x10, prcstack=1500,
                     osrev="Q9-OS", instal="Q9", sysgo="sysgo", sparam="",
                     sysdev="/dd", consol="/term", clock="", extens="OS9P2",
                     ioman="ioman", preio="", mempri=250, memblk=0x100, memlo=0,
                     memhi=0x01000000, memname="DRAM", edition=1)
SCF_DEFAULTS = dict(port=0xFFFFF000, vector=80, irqlvl=3, prior=5, mode=0x33,
                    upc=0, bso=1, dlo=0, eko=1, alf=1, nul=0, pau=0, pag=24,
                    bsp=0x08, dele=0x18, eor=0x0D, eof=0x1B, rpr=0x04, dup=0x01,
                    psc=0x17, int=0x03, qut=0x05, bse=0x08, ovf=0x07, par=0,
                    bau=0x0F, xon=0x11, xoff=0x13, tab=0x09, tabs=4, fmgr="scf",
                    edition=1)
PIPE_DEFAULTS = dict(mode=0xB7, fmgr="pipeman", driver="null", edition=1)


#--------------------------------------------------------------------------------------------------
# Function:     parse
# Description:  Applies key=value arguments to a copy of the defaults ("del" is stored as "dele",
#               a Python keyword workaround, and copied back).
# Parameter:    defaults                         dict of defaults
#               args                             list of "key=value"
# Return:       dict                             field values
#--------------------------------------------------------------------------------------------------
def parse(defaults, args):
    o = dict(defaults)
    for kv in args:
        k, v = kv.split("=", 1)
        if k == "del":
            k = "dele"
        if isinstance(o.get(k), str):
            o[k] = v
        else:
            o[k] = int(v, 0)
    o["del"] = o["dele"] if "dele" in o else 0
    return o


#--------------------------------------------------------------------------------------------------
# Function:     main
# Description:  Command line: kind, names, key=value options, -o output file.
# Parameter:    -
# Return:       -
#--------------------------------------------------------------------------------------------------
def main():
    a = sys.argv[1:]
    if "-o" not in a:
        raise SystemExit(__doc__)
    i = a.index("-o")
    out = a[i + 1]
    del a[i:i + 2]
    kind = a[0] if a else ""
    if kind == "init":
        data = build_init(parse(INIT_DEFAULTS, a[1:]))
    elif kind == "scf":
        data = build_scf(a[1], a[2], parse(SCF_DEFAULTS, a[3:]))
    elif kind == "pipe":
        data = build_pipe(a[1], parse(PIPE_DEFAULTS, a[2:]))
    else:
        raise SystemExit("unknown kind: %s" % kind)
    with open(out, "wb") as f:
        f.write(data)


if __name__ == "__main__":
    main()
