#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         q9_procdesc_map.py
#
# Description:  Layout table of the process descriptor. Every process has a descriptor of $400
#               bytes (D_ProcSz / Q9M_PROCDESC_SIZE) with the standard fields and the Q9 extensions
#               (allocation bounds, sleep ticks, trap table, debugger cells). The tool checks that
#               no field overlaps another and that all fields lie inside the $400 window, and keeps
#               docs/KERNEL_PROCESS_DESCRIPTOR.md up to date.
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
# Usage:
#   q9_procdesc_map.py --check [--doc <file>]
#   q9_procdesc_map.py --write <file>
#   q9_procdesc_map.py --list
#--------------------------------------------------------------------------------------------------
import argparse
import os
import sys

DESC_SIZE = 0x400

# (offset, size, name, sources, description)
FIELDS = [
    (0x000, 2, "P$ID", "q9m68k_firstproc.c", "process id (1-based)"),
    (0x008, 4, "P$sp", "q9m68k_firstproc.c; entry.a", "saved kernel stack pointer (SavedSP)"),
    (0x00C, 4, "P$usp", "q9m68k_firstproc.c; chain.c; icpt.c; entry.a", "saved user stack pointer (program in user mode)"),
    (0x014, 4, "P$User", "q9m68k_firstproc.c", "group/user number"),
    (0x018, 2, "P$Prior", "q9m68k_sched.c; firstproc.c", "priority (1..255)"),
    (0x01A, 2, "P$Age", "q9m68k_sched.c", "age for the scheduler"),
    (0x01D, 1, "P$State", "q9m68k_sched.c; entry.a", "state (a=active, w=waiting, s=sleeping, p=semaphore, z=zombie)"),
    (0x026, 2, "P$Signal", "q9m68k_procsleep.c; icpt.c", "pending signal code"),
    (0x028, 4, "P$SigVec", "q9m68k_procsleep.c; icpt.c", "intercept routine address"),
    (0x02C, 4, "P$SigDat", "q9m68k_procsleep.c; icpt.c", "intercept routine data area"),
    (0x030, 4, "P$QueueN", "q9m68k_sched.c; firstproc.c", "next descriptor in the ready/wait queue"),
    (0x034, 4, "P$QueueP", "q9m68k_sched.c; firstproc.c", "previous descriptor in the ready/wait queue"),
    (0x038, 4, "P$PModul", "q9m68k_firstproc.c; debug.c", "primary module header pointer"),
    (0x03C, 40, "P$Except", "q9m68k_strap.c", "exception vectors (10 longs, Q$STrap)"),
    (0x064, 40, "P$ExStk", "q9m68k_strap.c", "exception stack frames (10 longs, Q$STrap)"),
    (0x148, 32, "P$DIO", "q9m68k_firstproc.c", "default I/O path data (32 bytes)"),
    (0x168, 64, "P$Path", "q9m68k_iopath.c; firstproc.c", "local path table (32 words)"),
    (0x1B0, 4, "Q9M_PROCDESC_ALLOCBASE_OFF", "q9m68k_mem.c; firstproc.c", "base address of the primary memory"),
    (0x1B4, 4, "Q9M_PROCDESC_ALLOCSIZE_OFF", "q9m68k_mem.c; firstproc.c", "size of the primary memory"),
    (0x1B8, 4, "Q9M_PROCDESC_PARENT_OFF", "q9m68k_procend.c; firstproc.c", "parent descriptor"),
    (0x1C0, 4, "Q9M_PROCDESC_EXITSTATUS_OFF", "q9m68k_procend.c; firstproc.c", "exit status"),
    (0x1C4, 4, "Q9M_PROCDESC_SLEEPTICKS_OFF", "q9m68k_procsleep.c; sched.c", "remaining sleep ticks"),
    (0x1C8, 4, "Q9M_PROCDESC_ENTRYPC_OFF", "q9m68k_firstproc.c; chain.c", "start program counter (entry address)"),
    (0x1CC, 4, "P$IcptDepth", "q9m68k_icpt.c", "intercept nesting depth"),
    (0x1D0, 4, "EvMin", "q9m68k_event.c", "event wait range, lower bound"),
    (0x1D4, 4, "EvMax", "q9m68k_event.c", "event wait range, upper bound"),
    (0x1D8, 4, "P$IcptFrame", "q9m68k_icpt.c; chain.c", "frame the next Q$RTE returns to (0 = none)"),
    (0x210, 1, "P$SigLvl", "q9m68k_procsleep.c; procend.c", "signal mask level"),
    (0x2C0, 4, "P$DbgReg", "q9m68k_firstproc.c; procend.c", "debugger: register set frame"),
    (0x2C4, 4, "P$DbgPar", "q9m68k_firstproc.c; procend.c", "debugger: parent descriptor"),
    (0x2C8, 4, "P$DbgIns", "q9m68k_firstproc.c; procend.c", "debugger: remaining instruction budget"),
    (0x2CC, 4, "P$DbgTotal", "q9m68k_firstproc.c; procend.c", "debugger: total executed instructions"),
    (0x2D0, 4, "P$DbgBps", "q9m68k_firstproc.c", "debugger: breakpoint count"),
    (0x2D4, 4, "P$DbgBpn", "q9m68k_firstproc.c", "debugger: breakpoint address list"),
    (0x2D8, 180, "Q9M_PROCDESC_TRAPTBL_OFF", "q9m68k_traplink.c; entry.a", "trap handler table (15 x 12 bytes: module/exec/static)"),
    (0x38C, 60, "Q9M_TRAPTBL_SIZE_BASE", "q9m68k_traplink.c; procend.c", "trap handler memory sizes (15 x 4 bytes)"),
    (0x3E0, 1, "Q9DBG_PD_DEPTH", "q9m68k_dbg.c", "trace nesting depth"),
    (0x3F8, 2, "Q9M_PROCDESC_RESUMETRAP_OFF", "q9m68k_entry.a", "Q9M_InTrapPath of the preempted process"),
]


#--------------------------------------------------------------------------------------------------
# Function:     check_overlaps
# Description:  Finds fields that reach beyond the descriptor or into the next field.
# Parameter:    fields  field list
# Return:       list of problem texts
#--------------------------------------------------------------------------------------------------
def check_overlaps(fields):
    problems = []
    srt = sorted(fields, key=lambda f: f[0])
    for i, (off_a, sz_a, name_a, src_a, _) in enumerate(srt):
        if off_a + sz_a > DESC_SIZE:
            problems.append("field %s ($%03X, %d bytes) reaches beyond the descriptor end ($%03X)" %
                            (name_a, off_a, sz_a, DESC_SIZE))
        for off_b, sz_b, name_b, src_b, _ in srt[i + 1:]:
            if off_a + sz_a > off_b:
                problems.append("collision of %s ($%03X..$%03X, %s) and %s ($%03X..$%03X, %s): %d bytes overlap" %
                                (name_a, off_a, off_a + sz_a - 1, src_a, name_b, off_b, off_b + sz_b - 1, src_b,
                                 off_a + sz_a - off_b))
    return problems


#--------------------------------------------------------------------------------------------------
# Function:     compute_gaps
# Description:  Lists the unused ranges of the descriptor.
# Parameter:    fields  field list
# Return:       list of (start, size)
#--------------------------------------------------------------------------------------------------
def compute_gaps(fields):
    gaps, cur = [], 0
    for off, sz, _, _, _ in sorted(fields, key=lambda f: f[0]):
        if off > cur:
            gaps.append((cur, off - cur))
        cur = max(cur, off + sz)
    if cur < DESC_SIZE:
        gaps.append((cur, DESC_SIZE - cur))
    return gaps


#--------------------------------------------------------------------------------------------------
# Function:     generate_doc
# Description:  Builds the Markdown document with status, layout table and gaps.
# Parameter:    fields  field list, problems  problem texts
# Return:       Markdown text
#--------------------------------------------------------------------------------------------------
def generate_doc(fields, problems):
    lines = ["# Process descriptor layout (Q9-OS)", "",
             "Generated by `tools/q9_procdesc_map.py --write` and checked in the build",
             "(`--check --doc`). It documents the fields of the process descriptor, which lie in",
             "its first $400 bytes. The descriptor itself is `D_ProcSz` bytes ($400 + system",
             "stack size of the init module + $600 reserve of the C kernel, rounded up to 16;",
             "$FE0 with init stack size $5DC, q9m68k_config.h and q9m68k_tables.c): the rest, from",
             "$400 to the end, is the system stack of the process, with the guard long Q9M_SYSSTK_GUARD",
             "at $400 (see [USER_STATE_PLAN.md](USER_STATE_PLAN.md)).", "",
             "## Check status", ""]
    if problems:
        lines += ["> [!CAUTION]", "> **Layout violations found:**"] + ["> - " + p for p in problems] + [""]
    else:
        lines += ["> [!NOTE]", "> No collisions or overlaps in the $400 window. All fields are separate.", ""]
    lines += ["## Layout", "", "| Offset | Size | Name | Sources | Description |", "|---|---:|---|---|---|"]
    for off, sz, name, src, desc in sorted(fields, key=lambda f: f[0]):
        lines.append("| `$%03X` | %d | `%s` | %s | %s |" % (off, sz, name, src, desc))
    lines += ["", "## Free ranges", "", "| Range | Size (bytes) | Use |", "|---|---:|---|"]
    for start, sz in compute_gaps(fields):
        note = "free for future extensions"
        if start < 0x03C:
            note = "standard fields / reserved"
        elif start >= 0x08C and start + sz <= 0x148:
            note = "reserved trap area of the standard layout"
        elif start >= 0x1D8 and start + sz <= 0x210:
            note = "free between event and signal fields"
        elif start >= 0x211 and start + sz <= 0x2C0:
            note = "free before the debugger fields"
        elif start >= 0x3C8 and start + sz <= 0x3E0:
            note = "free behind the trap size table"
        lines.append("| `$%03X`-`$%03X` | %d | %s |" % (start, start + sz - 1, sz, note))
    return "\n".join(lines) + "\n"


#--------------------------------------------------------------------------------------------------
# Function:     main
# Description:  Runs --list, --write or --check.
# Parameter:    -
# Return:       exit code
#--------------------------------------------------------------------------------------------------
def main():
    parser = argparse.ArgumentParser(description="Check and document the process descriptor layout.")
    parser.add_argument("--check", action="store_true", help="check the layout")
    parser.add_argument("--doc", help="document to compare (docs/KERNEL_PROCESS_DESCRIPTOR.md)")
    parser.add_argument("--write", help="document to write")
    parser.add_argument("--list", action="store_true", help="table to stdout")
    args = parser.parse_args()
    problems = check_overlaps(FIELDS)
    if args.list:
        sys.stdout.write(generate_doc(FIELDS, problems))
        return 0
    if args.write:
        with open(args.write, "w", encoding="utf-8", newline="\n") as f:
            f.write(generate_doc(FIELDS, problems))
        print("written: %s (%d fields, %d problems)" % (args.write, len(FIELDS), len(problems)))
        return 1 if problems else 0
    if args.check:
        if problems:
            print("FAIL  layout violations in the process descriptor:")
            for p in problems:
                print("  - " + p)
            return 1
        print("ok    process descriptor layout: %d fields, no overlap" % len(FIELDS))
        if args.doc:
            if not os.path.exists(args.doc) or open(args.doc, encoding="utf-8").read() != generate_doc(FIELDS, []):
                print("FAIL  document %s is missing or outdated (regenerate with --write)" % args.doc)
                return 1
            print("ok    document %s is up to date" % os.path.basename(args.doc))
        return 0
    parser.print_help()
    return 0


if __name__ == "__main__":
    sys.exit(main())
