#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         setsys_table.py
#
# Description:  Classifies the system globals for Q$SetSys. Q$SetSys reads and changes system
#               globals by their offset; this kernel keeps only part of them at the standard
#               offsets, so Q9M_ProcSetSys returns only values the kernel really keeps and an
#               unknown service error otherwise. The tool records for every variable of
#               q9m68k_sysglob.h whether it is implemented (readable / readable and writable) or
#               open with a reason, and checks: every variable is classified and every
#               classification belongs to a variable; every implemented variable appears with its
#               offset in q9m68k_setsys.c; with --doc the table is up to date.
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
# 26-12-02| 0.11| Note on the offsets that differ from the reference values                 | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage:
#   setsys_table.py --check [--doc <file>]   check (exit 1 on a violation)
#   setsys_table.py --write <file>           write the table as Markdown
#--------------------------------------------------------------------------------------------------
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
KDIR = os.path.dirname(HERE)
HDR = os.path.join(KDIR, "q9m68k_sysglob.h")
SRC = os.path.join(KDIR, "q9m68k_setsys.c")

# Reasons for "open": key -> text
REASON = {
    "A": "Q9 keeps process, path and module data in own pools and lists (see KERNEL_MEMORY_MAP.md); a pointer to a foreign structure would be wrong",
    "B": "the Q9 clock keeps day number, seconds (q9m68k_clock.c) and the tick counter, not these fields; possible as a virtual variable, not needed so far",
    "C": "hardware or function this system does not have or model (MMU/SPU, multiprocessor, cache control, FPU state, CPU32 registers)",
    "D": "interrupt management: Q9 keeps own tables (irqtab)",
    "E": "debugger, ROM and boot: return and entry fields are not implemented",
    "F": "memory management: Q9 has its own arena allocator, the standard fields (free list, block sizes) do not exist",
    "G": "internal scheduler or management state that Q9 keeps differently (aging, queues, alarm/thread lists, fast dispatch, idle)",
    "H": "configuration or id set at boot that Q9 does not keep as a variable; derivable from the init module or a build switch, not needed so far",
}

# Name -> (class, note). Classes: R = readable (Q9 keeps the value at this offset),
# W = readable and writable (Q9 value), V = readable, own Q9 value, O<reason> = open, X = end mark
CLS = {}


#--------------------------------------------------------------------------------------------------
# Function:     put
# Description:  Classifies a list of variable names.
# Parameter:    cls     class, names  blank separated names, note  note text
# Return:       -
#--------------------------------------------------------------------------------------------------
def put(cls, names, note=""):
    for n in names.split():
        CLS[n] = (cls, note)


put("R", "INIT COMPAT SYSCONF MODDIR PROC SYSPRC FPROC SYSROM EXCJMP TOTRAM SYSDIS USRDIS COMPAT2 SYSDBG",
    "real content of the system globals, set by the kernel at boot or while running")
put("R", "TICKS", "value of the Q9 tick counter (D_Ticks itself is not kept)")
put("V", "PROCSZ", "D_ProcSz: $400 + system stack size of the init module ($7E, at least $5DC) + $600 reserve of the C kernel, rounded up to 16 ($FE0 with init stack size $5DC)")
put("W", "TCKSEC", "Q9 value 100 (10 ms per tick); writable")
put("W", "TSLICE", "Q9 value 2 ticks; writable; $76 is an older code of the same cell")
put("W", "BLKSIZ", "Q9 value 4096, the growth size the C library asks for; writable")
put("W", "MINPTY", "scheduler field (q9m68k_sched.c): processes below are not picked; writable, super user only")
put("W", "MAXAGE", "scheduler field (q9m68k_sched.c): high priorities do not age, low ones up to D_MaxAge; writable, super user only")
put("OA", "PRCDBT PTHDBT DEVTBL DEVCNT DEVSIZ CACHE EVTBL EVID FORKS")
put("OB", "CLOCK YEAR MONTH DAY JULIAN SECOND TICK SLICE ELAPSE CLKMEM")
put("OC", "FPU FPUSIZE FPUMEM MPUTYP SPUMEM ADDRLIM SNOOPD IPID CPUS IPCMD CACHMODE DISINST DISDATA MBAR CRYSTAL IOGLOB MOVEMIN BOOTRAM")
put("OD", "IRQFLAG UNKIRQ SPURIRQ AUTIRQ2 VCTIRQ POLTBL FIRQVCT VCTJMP ABTSTK SYSSTK SSTKLM INIRQ FIRQOFF IRQOFF IRQSPOFF IRQHEADS")
put("OE", "DBGMEM DBGFLG PROFMEM")
put("OF", "MINBLK FREMEM ARENA FREEMEM ALLOCTYPE")
put("OG", "ACTIVQ SLEEPQ WAITQ ACTAGE THREAD ALARTH ALMQ1 ALMQ2 SIEZE PREEMPT FDISPQ FDISP FDISPSYS IDLE IDLEDATA SWITCHES NOSLEEP CIGAR")
put("OH", "ID NUMSIGS PRCDESCSTACK KERTYP BOOTFLAGS UNKN8A6 UNKN8A8")
put("X", "END", "end mark of the area ($1000), no variable")

# Offsets also used in the code for a variable
LEGACY = {"BLKSIZ": [0x7C], "TSLICE": [0x76, 0x42E]}


#--------------------------------------------------------------------------------------------------
# Function:     parse_header
# Description:  Reads the Q9_D_* defines of q9m68k_sysglob.h with comment text and status tag.
# Parameter:    -
# Return:       list of (name, offset, tag, text)
#--------------------------------------------------------------------------------------------------
def parse_header():
    rows = []
    rx = re.compile(r"^#define\s+Q9_D_(\w+)\s+(0x[0-9A-Fa-f]+)\s*(?://(.*))?$")
    for line in open(HDR, encoding="utf-8"):
        m = rx.match(line.rstrip("\n"))
        if not m:
            continue
        name, off, c = m.group(1), int(m.group(2), 16), " ".join((m.group(3) or "").split())
        st = re.search(r"\[([A-Z]+)", c)
        text = re.sub(r"\s*\[.*$", "", c)
        rows.append((name, off, st.group(1) if st else "-", text))
    return rows


#--------------------------------------------------------------------------------------------------
# Function:     check
# Description:  Checks classification completeness and that implemented offsets are in the code.
# Parameter:    rows    header rows
# Return:       list of error texts
#--------------------------------------------------------------------------------------------------
def check(rows):
    errs = []
    names = {r[0] for r in rows}
    errs += ["not classified: D_%s" % n for n in sorted(names) if n not in CLS]
    errs += ["classification without header variable: D_%s" % n for n in sorted(CLS) if n not in names]
    src = open(SRC, encoding="utf-8").read()
    for name, off, _, _ in rows:
        if CLS.get(name, ("?",))[0] in ("R", "V", "W"):
            offs = [off] + LEGACY.get(name, [])
            if not any(re.search(r"0x0*%X(?![0-9A-Fa-f])" % o, src, re.I) for o in offs):
                errs.append("D_%s is marked as implemented, but its offset 0x%X is not in q9m68k_setsys.c" % (name, off))
    return errs


#--------------------------------------------------------------------------------------------------
# Function:     render
# Description:  Builds the Markdown document.
# Parameter:    rows    header rows
# Return:       Markdown text
#--------------------------------------------------------------------------------------------------
def render(rows):
    out = ["# Q$SetSys: classification of the system globals\n",
           "<!-- generated by tools/setsys_table.py, do not edit by hand -->\n",
           "`Q$SetSys` reads and changes system globals by their offset (`D0.w`, `D1` = size 1/2/4 plus "
           "bit 31 for reading, `D2` = new value; output `D2` = previous value). Only a super user (group 0) "
           "may change values, and only `D_MinPty` and `D_MaxAge` are changeable by definition.\n",
           "This kernel keeps only part of the globals at the standard offsets; the others hold different "
           "data in its memory (`$55E` is not `D_MinPty` there, a scheduler reading it locked out every "
           "process). `Q$SetSys` therefore returns only values the kernel really keeps and an unknown "
           "service error otherwise: a guessed value is more dangerous than a clear error.\n",
           "Comparison with the reference values (2026-12-02): from `D_CachMode` on, most offsets of "
           "this kernel lie $348 below the reference values of the 68k system; on the reference system "
           "`D_DevCnt` at $8F6 gives its 32 device entries. These entries are marked `CONFLICT` with the "
           "reference offset and their former status in the header. The memory layout itself stays "
           "unchanged until it is aligned in a separate step.\n"]
    n_r = sum(1 for c, _ in CLS.values() if c == "R")
    n_v = sum(1 for c, _ in CLS.values() if c == "V")
    n_w = sum(1 for c, _ in CLS.values() if c == "W")
    n_o = sum(1 for c, _ in CLS.values() if c.startswith("O"))
    out.append("**Status:** %d variables in the header: %d readable at the standard offset, %d readable "
               "with an own Q9 value, %d readable and writable, %d open (with reason), 1 end mark.\n"
               % (len(rows), n_r, n_v, n_w, n_o))
    out.append("**Errors:** size not 1/2/4 → `Q$Param`; writing without super user → `Q$Permit`; writing a "
               "readable but not changeable variable → `Q$Param`; unknown or open variable → `Q$UnkSvc`.\n")
    out.append("## Reasons for \"open\"\n")
    out += ["- **%s** — %s" % (k, REASON[k]) for k in sorted(REASON)]
    out += ["", "## Table\n",
            "Column \"Header\" is the status of the offset in `q9m68k_sysglob.h` (CHECKED = confirmed by "
            "running external modules, LISTED = from the published interface, OPEN = expected, CONFLICT = "
            "uncertain).\n",
            "| Variable | Offset | Q9 | Reason / note | Header |", "|---|---|---|---|---|"]
    label = {"R": "✅ readable", "V": "✅ readable (Q9 value)", "W": "✅ readable + writable", "X": "—"}
    for name, off, st, text in sorted(rows, key=lambda r: r[1]):
        cls, note = CLS[name]
        if cls.startswith("O"):
            q9, why = "⬜ open %s" % cls[1], text
        else:
            q9, why = label[cls], note or text
        out.append("| `D_%s` | `$%03X` | %s | %s | %s |" % (name, off, q9, why.replace("|", "/"), st))
    out.append("")
    return "\n".join(out)


#--------------------------------------------------------------------------------------------------
# Function:     main
# Description:  Runs --write or --check.
# Parameter:    argv    command line arguments
# Return:       exit code
#--------------------------------------------------------------------------------------------------
def main(argv):
    rows = parse_header()
    if "--write" in argv:
        path = argv[argv.index("--write") + 1]
        open(path, "w", encoding="utf-8", newline="\n").write(render(rows))
        print("written: %s (%d variables)" % (path, len(rows)))
        return 0
    errs = check(rows)
    if "--doc" in argv:
        path = argv[argv.index("--doc") + 1]
        cur = open(path, encoding="utf-8").read() if os.path.exists(path) else None
        if cur != render(rows):
            errs.append("table %s is outdated or missing; regenerate with: tools/setsys_table.py --write %s" % (path, path))
    for e in errs:
        print("FAIL  " + e)
    if errs:
        return 1
    print("ok    Q$SetSys variables: %d classified, implemented ones are in the code" % len(rows))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
