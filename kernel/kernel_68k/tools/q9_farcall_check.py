#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         q9_farcall_check.py
#
# Description:  Checks that q9m68k_entry.a calls no C function with bsr. bsr reaches only +-32 KB
#               and the kernel is at that limit, so every call of a function not defined in
#               q9m68k_entry.a itself must use the macro Q9M_FARCALL. Exits 1 with the list of
#               violations.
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
# Usage: q9_farcall_check.py [q9m68k_entry.a]
#--------------------------------------------------------------------------------------------------
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "q9m68k_entry.a")
L = open(path, encoding="latin-1").read().split("\n")
name = os.path.basename(path)

labels = set()
for line in L:
    m = re.match(r"^([A-Za-z_][A-Za-z0-9_]*):", line) or re.match(r"^([A-Za-z_][A-Za-z0-9_]*)\s+(equ|macro)\b", line)
    if m:
        labels.add(m.group(1))

bad = [(i + 1, m.group(1)) for i, line in enumerate(L)
       for m in [re.match(r"^\s+bsr\s+([A-Za-z_][A-Za-z0-9_]*)", line)] if m and m.group(1) not in labels]
for ln, target in bad:
    print("FAIL  %s:%d  bsr %s -- function outside the file, use Q9M_FARCALL" % (name, ln, target))
if not any(line.startswith("Q9M_FARCALL macro") for line in L):
    print("FAIL  macro Q9M_FARCALL missing in %s" % name)
    bad.append((0, "macro"))
if bad:
    sys.exit(1)
print("ok    far calls: no bsr to functions outside %s (%d Q9M_FARCALL calls)"
      % (name, sum(1 for line in L if re.match(r"^\s+Q9M_FARCALL\s", line))))
