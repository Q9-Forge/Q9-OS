#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         q9ioman_68k_emutest.py
#
# Description:  Checks the console log of the emulator test q9ioman_68k_emutest.a: every
#               expected line must be present. Prints one result line per check.
#               Usage: q9ioman_68k_emutest.py <console log> [label]; exit code 0 = all passed.
# Owner:        cla / afoe
# Version:      0.17
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
# 26-11-26| 0.11| Section par                                                              | cla
# 26-11-26| 0.12| Section file                                                             | cla
# 26-11-27| 0.13| Section file: Q$SGetSt                                                   | cla
# 26-11-27| 0.14| Section sys                                                              | cla
# 26-11-27| 0.15| Section user                                                             | cla
# 26-11-27| 0.16| Section user: exception without handler ends the process                 | cla
# 26-11-29| 0.17| Section file: E$BMode on write to a read-only path                       | cla
#---------+-----+--------------------------------------------------------------------------+------

import re
import sys

SECTIONS = r'(q9t|bind|att [nt]|term|rbf|exit|par|file|sys|user|done) '

ATTACH_CHECKS = [
    ('cc=00', 'attach without error (driver init)'),
    ('drv=01', 'entry +0 = driver module'),
    ('port=01', 'static storage starts with the descriptor port'),
    ('users=01', 'user count 1 (service result and entry +16)'),
    ('re=02', 'second attach: same entry, 2 users'),
    ('dt1=01', 'detach: 1 user left'),
    ('dt2=00', 'last detach (driver term)'),
    ('free=01', 'entry free afterwards'),
    ('again=E1', 'detach of a free entry: Q$Param error'),
]

EXPECTED = [
    ('q9t op cc=00', 'open on the test backend'),
    ('q9t op path=03', 'process path = first free one (0..2 in use)'),
    ('q9t op pp=80', 'kernel marks the path word with bit 15'),
    ('q9t op sp=01', 'path word holds the system path of the manager'),
    ('q9t rd cc=00', 'read without error'),
    ('q9t rd n=0B', 'read returns 11 bytes'),
    ('q9t rd ok=01', 'data = backend text'),
    ('q9t std ok=01', 'standard paths 0..2 unchanged'),
    ('q9t cl cc=00', 'close without error'),
    ('q9t cl pp=00', 'process path free after close'),
    ('q9t rd2 cc=01', 'read after close fails'),
    ('q9t rd2 err=C9', 'read after close: bad path number'),
    ('bind cc=00', 'device "term" bound'),
    ('bind desc=01', 'descriptor = own link of "term"'),
    ('bind port=01', 'port from the descriptor'),
    ('bind fmgr=01', 'file manager = "scf" (name from the descriptor)'),
    ('bind open=01', 'open entry from the file manager table'),
    ('bind drv=01', 'driver = "sc68681"'),
    ('bind init=01', 'init entry from the driver table'),
    ('bind mem=01', 'static storage size of the driver'),
    ('bind nodev cc=01', 'unknown device fails'),
    ('bind nodev err=DD', 'unknown device: module not found'),
] + [('att %s %s' % (tag, key), '%s: %s' % (dev, what))
     for tag, dev in (('n', 'nil/null'), ('t', 'term/sc68681'))
     for key, what in ATTACH_CHECKS] + [
    ('term op cc=00', 'open "/term" through SCF'),
    ('term op path=03', 'process path = first free one'),
    ('term op sp=21', 'path word holds file manager path 33'),
    ('term hello', 'written line appears on the console'),
    ('term wl cc=00', 'write line without error'),
    ('term wl n=0B', 'write line reports 11 bytes'),
    ('term cl cc=00', 'close without error'),
    ('term cl pp=00', 'process path free after close'),
    ('term users=01', 'nothing left attached to "term"'),
    ('rbf op cc=00', 'open "/dd/SYS/motd" through RBF'),
    ('rbf rd cc=00', 'read without error'),
    ('rbf rd n=0A', 'read returns the 10 bytes of the file'),
    ('rbf rd ok=01', 'file content matches'),
    ('rbf cl cc=00', 'close without error'),
    ('rbf users=01', 'nothing left attached to "dd"'),
    ('exit fork cc=00', 'child started'),
    ('exit st=00', 'child exits with status 0'),
    ('exit users=01', 'process exit closed the open path'),
    ('par fork err=00', 'two children started'),
    ('par st=00', 'both children: 8 rounds open/read/close on /dd while the other one runs'),
    ('par users=01', 'nothing left attached to "dd" after both children'),
    ('file md cc=00', 'make directory /dd/ET'),
    ('file cr cc=00', 'create /dd/ET/data'),
    ('file wr n=0B', 'write 11 bytes'),
    ('file pos=0B', 'GetStt SS_Pos: position after the write'),
    ('file sk cc=00', 'seek to 0'),
    ('file rd n=0B', 'read returns the 11 bytes'),
    ('file rd ok=01', 'data = written text'),
    ('file sz=0B', 'GetStt SS_Size: file size 11'),
    ('file sg dev=01', 'SGetSt SS_DevNm on the system path: "dd"'),
    ('file sg opt=01', 'SGetSt SS_Opt: device type RBF'),
    ('file sg sz err=D0', 'SGetSt of another code: E$UnkSvc (reference manager)'),
    ('file ss cc=00', 'SetStt SS_Size 4'),
    ('file sz2=04', 'GetStt SS_Size: file size 4'),
    ('file cl cc=00', 'close without error'),
    ('file cr2 err=DA', 'create of an existing name: E$CEF'),
    ('file dl err=00', 'delete /dd/ET/data'),
    ('file gone err=D8', 'open after delete: E$PNNF'),
    ('file users=01', 'nothing left attached to "dd"'),
    ('file cd cc=00', 'change the data directory to /dd/ET'),
    ('file rel cc=00', 'create "rel" relative to the data directory'),
    ('file abs cc=00', 'open it as /dd/ET/rel'),
    ('file bm err=CB', 'write on a path opened for reading: E$BMode (reference manager)'),
    ('sys rd n=0A', 'system state: read returns the 10 bytes of /dd/SYS/motd'),
    ('sys rd ok=01', 'system state: content matches'),
    ('sys sp=01', 'system state: open returns a system path number (33 and up)'),
    ('sys dup=01', 'system state: dup returns the same system path'),
    ('sys pp=00', 'system state: the process path table is not touched'),
    ('sys users=02', 'system state: both closes ended the path ("dd" keeps the data directory user of the file section, plus the own one of the check)'),
    ('user priv=01', 'the program runs in user mode: "move sr" raises a privilege violation, caught by its Q$STrap handler'),
    ('user kill st=6C', 'a privilege violation without handler ends the process with status 100 + 8 (OS-9)'),
    ('done 00', 'end of the test program'),
]


#--------------------------------------------------------------------------------------------------
# Function:     test_lines
# Description:  Reads the console log and returns its test lines. Boot output without a line
#               end may precede the first test line, so each line is cut at its section name.
# Parameter:    path                             console log file
# Return:       list of str                      test lines
#--------------------------------------------------------------------------------------------------
def test_lines(path):
    text = open(path, 'rb').read().decode('latin1').replace('\r', '')
    lines = []
    for line in text.split('\n'):
        m = re.search(SECTIONS + r'.*', line)
        lines.append(m.group(0).strip() if m else line.strip())
    return lines


#--------------------------------------------------------------------------------------------------
# Function:     main
# Description:  Checks all expected lines and prints the result.
# Parameter:    argv                             command line
# Return:       int                              0 if all checks passed, 1 otherwise
#--------------------------------------------------------------------------------------------------
def main(argv):
    if len(argv) < 2:
        print('usage: q9ioman_68k_emutest.py <console log> [label]')
        return 2
    label = argv[2] if len(argv) > 2 else 'emu'
    lines = test_lines(argv[1])
    failed = 0
    for text, what in EXPECTED:
        ok = text in lines
        failed += not ok
        print('%s [%s] %s%s' % ('ok   ' if ok else 'FAIL ', label, what,
                                '' if ok else ' -- expected "%s"' % text))
    print('%d/%d checks passed' % (len(EXPECTED) - failed, len(EXPECTED)))
    if failed:
        print('test lines: ' + ' | '.join(l for l in lines if re.match(SECTIONS, l)))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
