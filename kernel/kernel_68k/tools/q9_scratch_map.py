#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         q9_scratch_map.py
#
# Description:  Map of the absolute kernel cells. The kernel keeps many values in fixed cells
#               ($1000-$3FFF and a diagnostic area from $150000). A cell is defined as equ in
#               q9m68k_entry.a and, where C needs it, as #define in a q9m68k_*.c/.h file. The tool
#               merges both spellings (Q9M_FModulScratch_TyLang = Q9M_FMODUL_SCRATCH_TYLANG) and
#               checks: no address holds two different cells, no cell reaches into the next one
#               (size from the comment, else 4 bytes), and every intended sharing is listed with a
#               reason in q9_scratch_shared.txt. Large tables come from q9_scratch_tables.txt.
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
#   q9_scratch_map.py --check [--doc <file>]   check (exit 1 on a violation); with --doc the
#                                              table must also be up to date
#   q9_scratch_map.py --write <file>           write the table as Markdown
#   q9_scratch_map.py --list                   table to stdout
#--------------------------------------------------------------------------------------------------
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
KDIR = os.path.dirname(HERE)
SHARED = os.path.join(HERE, "q9_scratch_shared.txt")
TABLES = os.path.join(HERE, "q9_scratch_tables.txt")

# Address windows of the absolute kernel cells.
WINDOWS = [(0x1000, 0x4000, "scratch"), (0x150000, 0x160000, "diagnostic")]
# Names inside a window that are offsets or constants, not cells.
NOT_CELL = re.compile(r"(_OFF|_OFFSET|_SIZE|_BYTES|_MAX|_MASK|_COUNT_MAX|_DEPTH)$|^Q9M_E_|^Q9_D_")


#--------------------------------------------------------------------------------------------------
# Function:     norm
# Description:  Merges the asm and C spelling of a name: lower case without underscores.
# Parameter:    name    cell name
# Return:       normalized name
#--------------------------------------------------------------------------------------------------
def norm(name):
    return re.sub(r"[_]", "", name).lower()


#--------------------------------------------------------------------------------------------------
# Function:     window_of
# Description:  Returns the name of the address window that holds addr, or None.
# Parameter:    addr    address
# Return:       window name or None
#--------------------------------------------------------------------------------------------------
def window_of(addr):
    for lo, hi, w in WINDOWS:
        if lo <= addr < hi:
            return w
    return None


#--------------------------------------------------------------------------------------------------
# Function:     size_from_comment
# Description:  Derives the cell size from its comment: a range "$A-$B", "up to $B", "N x Q9_u32",
#               "N bytes", .b/Q9_u8 (1), .w/Q9_u16 (2); else 4 bytes.
# Parameter:    comment comment text, addr cell address
# Return:       size in bytes
#--------------------------------------------------------------------------------------------------
def size_from_comment(comment, addr):
    if not comment:
        return 4
    m = re.search(r"\$([0-9A-Fa-f]{3,6})\s*-\s*\$([0-9A-Fa-f]{3,6})", comment)
    if m and int(m.group(1), 16) == addr and int(m.group(2), 16) >= addr:
        return int(m.group(2), 16) - addr + 1
    m = re.search(r"up to\s+(?:0x|\$)([0-9A-Fa-f]+)", comment)
    if m:
        end = int(m.group(1), 16)
        if end >= addr:
            return end - addr + 1
    m = re.search(r"(\d+)\s*x\s*(?:Q9_u32|4 bytes?)", comment)
    if m:
        return int(m.group(1)) * 4
    m = re.search(r"(\d+)\s*[- ]?bytes?\b", comment, re.I)
    if m:
        return int(m.group(1))
    if re.search(r"Q9_u8\b|\.b\b", comment):
        return 1
    if re.search(r"Q9_u16\b|\.w\b", comment):
        return 2
    return 4


#--------------------------------------------------------------------------------------------------
# Function:     read_asm
# Description:  Reads the cells defined by equ in q9m68k_entry.a.
# Parameter:    -
# Return:       list of cell dicts
#--------------------------------------------------------------------------------------------------
def read_asm():
    cells = []
    rx = re.compile(r"^([A-Za-z_][A-Za-z0-9_]*)[ \t]+equ[ \t]+\$([0-9A-Fa-f]{1,8})\b[ \t]*(\*.*)?$")
    with open(os.path.join(KDIR, "q9m68k_entry.a"), encoding="latin-1") as f:
        for ln, line in enumerate(f, 1):
            m = rx.match(line.rstrip("\n"))
            if not m:
                continue
            name, addr, comment = m.group(1), int(m.group(2), 16), (m.group(3) or "")
            if window_of(addr) is None or NOT_CELL.search(name):
                continue
            cells.append(dict(name=name, addr=addr, size=size_from_comment(comment, addr),
                              src="q9m68k_entry.a", line=ln, note=comment.strip("* ").strip()))
    return cells


#--------------------------------------------------------------------------------------------------
# Function:     read_c
# Description:  Reads the cells defined by #define in the q9m68k_*.c/.h files.
# Parameter:    -
# Return:       list of cell dicts
#--------------------------------------------------------------------------------------------------
def read_c():
    cells = []
    rx = re.compile(r"^\s*#\s*define\s+([A-Za-z_][A-Za-z0-9_]*)\s+\(?(?:\(\w+\))?\s*(0x[0-9A-Fa-f]+)[UL]*\)?"
                    r"\s*(?:/\*(.*?)\*/|//(.*))?\s*$")
    for fn in sorted(os.listdir(KDIR)):
        if not fn.endswith((".c", ".h")) or not fn.startswith("q9m68k_"):
            continue
        with open(os.path.join(KDIR, fn), encoding="latin-1") as f:
            for ln, line in enumerate(f, 1):
                m = rx.match(line.rstrip("\n"))
                if not m:
                    continue
                name, addr = m.group(1), int(m.group(2), 16)
                comment = (m.group(3) or m.group(4) or "").strip()
                if window_of(addr) is None or NOT_CELL.search(name):
                    continue
                cells.append(dict(name=name, addr=addr, size=size_from_comment(comment, addr),
                                  src=fn, line=ln, note=comment))
    return cells


#--------------------------------------------------------------------------------------------------
# Function:     read_shared
# Description:  Reads q9_scratch_shared.txt: '$ADDRESS name1 name2 ... # reason'.
# Parameter:    -
# Return:       dict address -> (set of normalized names, reason)
#--------------------------------------------------------------------------------------------------
def read_shared():
    shared = {}
    if os.path.exists(SHARED):
        for line in open(SHARED, encoding="utf-8"):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            body, _, why = line.partition("#")
            parts = body.split()
            addr = int(parts[0].lstrip("$"), 16) if parts else None
            shared[addr] = (set(norm(n) for n in parts[1:]), why.strip())
    return shared


#--------------------------------------------------------------------------------------------------
# Function:     read_tables
# Description:  Reads q9_scratch_tables.txt: 'name $ADDRESS bytes # source' (large tables whose
#               extent follows only from slots * stride in the C code).
# Parameter:    -
# Return:       list of table dicts
#--------------------------------------------------------------------------------------------------
def read_tables():
    out = []
    if os.path.exists(TABLES):
        for line in open(TABLES, encoding="utf-8"):
            body, _, why = line.partition("#")
            parts = body.split()
            if len(parts) >= 3:
                out.append(dict(name="table:" + parts[0], addr=int(parts[1].lstrip("$"), 16),
                                size=int(parts[2], 0), srcs=["q9_scratch_tables.txt"], note=why.strip(),
                                asm=False, table=True))
    return out


#--------------------------------------------------------------------------------------------------
# Function:     merge
# Description:  Merges the cells. The asm cell is the identity; C defines on the same address are
#               aliases; C defines without an asm cell are own cells. A cell at the base address of
#               a table is the table itself and becomes an alias of it.
# Parameter:    asm, c  cell lists, tables  table list
# Return:       sorted list of cells and tables
#--------------------------------------------------------------------------------------------------
def merge(asm, c, tables):
    cells = {}
    for a in asm:
        key = (a["addr"], norm(a["name"]))
        if key in cells:
            cells[key]["srcs"].append("%s:%d" % (a["src"], a["line"]))
            continue
        cells[key] = dict(name=a["name"], addr=a["addr"], size=a["size"], note=a["note"], asm=True,
                          srcs=["%s:%d" % (a["src"], a["line"])], aliases=[])
    asm_addrs = {}
    for e in cells.values():
        asm_addrs.setdefault(e["addr"], []).append(e)
    for cd in c:
        hit = asm_addrs.get(cd["addr"])
        if hit:
            hit[0]["aliases"].append("%s (%s:%d)" % (cd["name"], cd["src"], cd["line"]))
            hit[0]["size"] = max(hit[0]["size"], cd["size"])
            continue
        key = (cd["addr"], norm(cd["name"]))
        if key in cells:
            continue
        same = [e for e in cells.values() if e["addr"] == cd["addr"] and not e["asm"]]
        if same:
            same[0]["aliases"].append("%s (%s:%d)" % (cd["name"], cd["src"], cd["line"]))
            continue
        cells[key] = dict(name=cd["name"], addr=cd["addr"], size=cd["size"], note=cd["note"], asm=False,
                          srcs=["%s:%d" % (cd["src"], cd["line"])], aliases=[])
    base = {t["addr"]: t for t in tables}
    kept = []
    for e in cells.values():
        t = base.get(e["addr"])
        if t is not None and (("BASE" in e["name"].upper() and e["size"] <= 4 + 256)
                              or e["name"].lower().endswith(("base", "tabbase"))):
            t.setdefault("aliases", []).append("%s (%s)" % (e["name"], e["srcs"][0]))
            continue
        kept.append(e)
    return sorted(kept + tables, key=lambda e: (e["addr"], e["name"]))


#--------------------------------------------------------------------------------------------------
# Function:     check
# Description:  Finds addresses with two different asm cells and overlapping cells, except the
#               sharings listed in q9_scratch_shared.txt.
# Parameter:    cells   merged cells, shared  allowed sharings
# Return:       list of problem texts
#--------------------------------------------------------------------------------------------------
def check(cells, shared):
    problems = []
    by_addr = {}
    for e in cells:
        if not e.get("table"):
            by_addr.setdefault(e["addr"], []).append(e)
    for addr, group in sorted(by_addr.items()):
        asm_group = [e for e in group if e["asm"]]
        if len(asm_group) > 1:
            allowed = shared.get(addr)
            if allowed and set(norm(e["name"]) for e in asm_group) <= allowed[0]:
                continue
            problems.append("address $%X used twice: %s" %
                            (addr, "; ".join("%s (%s)" % (e["name"], e["srcs"][0]) for e in asm_group)))
    for i, a in enumerate(cells):
        end = a["addr"] + a["size"]
        for b in cells[i + 1:]:
            if b["addr"] >= end:
                break
            if b["addr"] == a["addr"] and not (a.get("table") or b.get("table")):
                continue
            allowed = shared.get(a["addr"]) or shared.get(b["addr"])
            if allowed and {norm(a["name"]), norm(b["name"])} <= allowed[0]:
                continue
            problems.append("%s ($%X, %d bytes, %s) overlaps %s ($%X, %s)" %
                            (a["name"], a["addr"], a["size"], a["srcs"][0], b["name"], b["addr"], b["srcs"][0]))
    return problems


#--------------------------------------------------------------------------------------------------
# Function:     gaps
# Description:  Lists the free gaps in the address windows.
# Parameter:    cells   merged cells
# Return:       list of (size, first, last, window)
#--------------------------------------------------------------------------------------------------
def gaps(cells):
    out = []
    for lo, hi, w in WINDOWS:
        last = lo
        for e in cells:
            if not (lo <= e["addr"] < hi):
                continue
            if e["addr"] > last:
                out.append((e["addr"] - last, last, e["addr"] - 1, w))
            last = max(last, e["addr"] + e["size"])
        if hi > last:
            out.append((hi - last, last, hi - 1, w))
    return out


#--------------------------------------------------------------------------------------------------
# Function:     render
# Description:  Builds the Markdown table. Line numbers are left out on purpose, so a shift in
#               the sources does not make the table outdated.
# Parameter:    cells   merged cells, shared  allowed sharings
# Return:       Markdown text
#--------------------------------------------------------------------------------------------------
def render(cells, shared):
    lines = ["# Kernel memory map (absolute cells)", "",
             "Generated by `tools/q9_scratch_map.py --write` and checked against the sources in the",
             "build (`--check`). Do not edit by hand.", "",
             "**Rules:** every cell belongs to exactly one function. Two names on the same address",
             "are allowed only if they are listed with a reason in `tools/q9_scratch_shared.txt`",
             "(they never live at the same time). Whoever adds a cell regenerates this table and",
             "checks the gaps below.", "",
             "| Address | Size | Name | Source | Note |", "|---|---:|---|---|---|"]
    for e in cells:
        shared_mark = " (shared, see shared list)" if e["addr"] in shared else ""
        al = ("; C: " + ", ".join(x.split(" (")[0] for x in e.get("aliases", [])[:3])) if e.get("aliases") else ""
        lines.append("| `$%06X` | %d | `%s`%s | %s%s | %s |" % (
            e["addr"], e["size"], e["name"], shared_mark, re.sub(r":\d+", "", ", ".join(e["srcs"][:1])), al,
            e["note"].replace("|", "/")[:70]))
    lines += ["", "## Free gaps (>= 16 bytes)", "", "| Range | Bytes | Window |", "|---|---:|---|"]
    for size, a, b, w in sorted(gaps(cells), reverse=True):
        if size >= 16:
            lines.append("| `$%06X`-`$%06X` | %d | %s |" % (a, b, size, w))
    return "\n".join(lines) + "\n"


#--------------------------------------------------------------------------------------------------
# Function:     main
# Description:  Runs --list, --write or --check.
# Parameter:    argv    command line arguments
# Return:       exit code
#--------------------------------------------------------------------------------------------------
def main(argv):
    shared = read_shared()
    cells = merge(read_asm(), read_c(), read_tables())
    if "--list" in argv:
        sys.stdout.write(render(cells, shared))
        return 0
    if "--write" in argv:
        path = argv[argv.index("--write") + 1]
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(render(cells, shared))
        print("written: %s (%d cells)" % (path, len(cells)))
        return 0
    problems = check(cells, shared)
    if "--doc" in argv:
        doc = argv[argv.index("--doc") + 1]
        have = open(doc, encoding="utf-8").read() if os.path.exists(doc) else ""
        if have != render(cells, shared):
            problems.append("table %s is outdated or missing; regenerate with: "
                            "tools/q9_scratch_map.py --write %s" % (doc, doc))
    for p in problems:
        print("FAIL  " + p)
    if problems:
        print("memory map check: %d violations in %d cells" % (len(problems), len(cells)))
        return 1
    print("ok    memory map check: %d cells, no double use, no overlap" % len(cells))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
