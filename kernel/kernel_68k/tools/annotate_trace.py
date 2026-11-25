#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         annotate_trace.py
#
# Description:  Assigns every line of an instruction trace (emulator dump made with
#               Q9_TRACE_INSTR=1) to module + symbol and follows the call/return balance (bsr/jsr
#               against rts/rte) to find the place where the real return address does not match the
#               last pushed one, i.e. a stack error. The module directory (load addresses) is
#               always read from the dump; only the choice of the module files is given on the
#               command line. Needs the Python package capstone. The kernel symbol map comes from
#               l68 -s (see build.sh).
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
# Usage: annotate_trace.py <dump.txt> [--tail N] [--mod NAME=PATH ...] [--kernel-map PATH]
#--------------------------------------------------------------------------------------------------
import re
import sys
from pathlib import Path

import capstone

# Default paths (kernel_68k/build), changeable with --mod/--kernel-map.
_BUILD = Path(__file__).resolve().parent.parent / "build"
DEFAULT_KERNEL_PATH = str(_BUILD / "q9kernel")
DEFAULT_KERNEL_MAP = str(_BUILD / "q9kernel_symcheck_map.txt")

MOD_FILES = {
    "q9kernel": DEFAULT_KERNEL_PATH,
}
KERNEL_MAP = DEFAULT_KERNEL_MAP


#--------------------------------------------------------------------------------------------------
# Function:     load_moddir
# Description:  Reads the module directory (HdrPtr, size, name) from the dump.
# Parameter:    dump_text
# Return:       list of (name, base, size)
#--------------------------------------------------------------------------------------------------
def load_moddir(dump_text):
    mods = []
    for m in re.finditer(r'HdrPtr=([0-9a-fA-F]+)\s+Groesse=([0-9a-fA-F]+)\s+\S+\s+Name="([^"]+)"', dump_text):
        base = int(m.group(1), 16)
        size = int(m.group(2), 16)
        name = m.group(3)
        mods.append((name, base, size))
    mods.sort(key=lambda x: x[1])
    return mods


#--------------------------------------------------------------------------------------------------
# Function:     load_kernel_symbols
# Description:  Symbol table of the l68 map: offset relative to the module start.
# Parameter:    -
# Return:       sorted list of (offset, name)
#--------------------------------------------------------------------------------------------------
def load_kernel_symbols():
    text = Path(KERNEL_MAP).read_text()
    syms = re.findall(r'(\S+)\s+(COD|DAT)\s+([0-9a-fA-F]{8})', text)
    out = [(int(o, 16), n) for n, t, o in syms]
    out.sort()
    return out


#--------------------------------------------------------------------------------------------------
# Function:     resolve_symbol
# Description:  Finds the symbol at or below offset.
# Parameter:    symtab, offset
# Return:       (name, distance)
#--------------------------------------------------------------------------------------------------
def resolve_symbol(symtab, offset):
    lo, hi = 0, len(symtab)
    best = None
    while lo < hi:
        mid = (lo + hi) // 2
        if symtab[mid][0] <= offset:
            best = symtab[mid]
            lo = mid + 1
        else:
            hi = mid
    if best is None:
        return "?", offset
    return best[1], offset - best[0]


class ModuleMap:
    #--------------------------------------------------------------------------------------------------
    # Function:     __init__
    # Description:  Keeps the module list and loads the module files and kernel symbols.
    # Parameter:    mods
    # Return:       -
    #--------------------------------------------------------------------------------------------------
    def __init__(self, mods):
        self.mods = mods  # (name, base, size) sorted by base
        self.data = {}
        self.symtab = load_kernel_symbols()
        for name, base, size in mods:
            path = MOD_FILES.get(name)
            if path and Path(path).exists():
                self.data[name] = (base, Path(path).read_bytes())

    #--------------------------------------------------------------------------------------------------
    # Function:     locate
    # Description:  Finds the module that holds addr (base and size from the dump).
    # Parameter:    addr
    # Return:       (name, base, offset) or Nones
    #--------------------------------------------------------------------------------------------------
    def locate(self, addr):
        for name, base, size in self.mods:
            if base <= addr < base + size:
                return name, base, addr - base
        return None, None, None

    #--------------------------------------------------------------------------------------------------
    # Function:     annotate
    # Description:  Label of an address: module+offset, for the kernel also symbol+offset.
    # Parameter:    addr
    # Return:       text
    #--------------------------------------------------------------------------------------------------
    def annotate(self, addr):
        name, base, off = self.locate(addr)
        if name is None:
            return f"0x{addr:08x} [unknown module]"
        label = f"0x{addr:08x} [{name}+0x{off:x}]"
        if name == "q9kernel":
            sym, delta = resolve_symbol(self.symtab, off)
            label += f" ~{sym}+0x{delta:x}"
        return label

    #--------------------------------------------------------------------------------------------------
    # Function:     disasm_one
    # Description:  Decodes the instruction at addr (capstone).
    # Parameter:    addr
    # Return:       capstone instruction or None
    #--------------------------------------------------------------------------------------------------
    def disasm_one(self, addr):
        name, base, off = self.locate(addr)
        if name is None or name not in self.data:
            return None
        modbase, blob = self.data[name]
        chunk = blob[off:off + 12]
        if not chunk:
            return None
        md = capstone.Cs(capstone.CS_ARCH_M68K, capstone.CS_MODE_M68K_040)
        for insn in md.disasm(chunk, addr):
            return insn
        return None


#--------------------------------------------------------------------------------------------------
# Function:     is_call
# Description:  True for bsr/jsr.
# Parameter:    mnem
# Return:       bool
#--------------------------------------------------------------------------------------------------
def is_call(mnem):
    # Capstone may append a size suffix to the mnemonic ("bsr.l"), so check by prefix.
    return mnem.startswith("jsr") or mnem.startswith("bsr")


#--------------------------------------------------------------------------------------------------
# Function:     is_return
# Description:  True for rts/rte.
# Parameter:    mnem
# Return:       bool
#--------------------------------------------------------------------------------------------------
def is_return(mnem):
    return mnem.startswith("rts") or mnem.startswith("rte")


#--------------------------------------------------------------------------------------------------
# Function:     main
# Description:  Loads dump and modules, annotates the trace and prints open calls and anomalies.
# Parameter:    -
# Return:       -
#--------------------------------------------------------------------------------------------------
def main():
    global KERNEL_MAP
    args = sys.argv[1:]
    path = args[0]
    tail = None
    if "--tail" in args:
        tail = int(args[args.index("--tail") + 1])
    if "--kernel-map" in args:
        KERNEL_MAP = args[args.index("--kernel-map") + 1]
    i = 0
    while i < len(args):
        if args[i] == "--mod":
            name, modpath = args[i + 1].split("=", 1)
            MOD_FILES[name] = modpath
            i += 1
        i += 1

    text = Path(path).read_text(errors="replace")
    mods = load_moddir(text)
    print("=== module directory (from the dump) ===")
    for name, base, size in mods:
        print(f"  {name:10s} base=0x{base:08x} size=0x{size:x} end=0x{base+size:x}")
    mm = ModuleMap(mods)

    lines = []
    in_trace = False
    for line in text.splitlines():
        if line.startswith("--- Instruktionsspur"):
            in_trace = True
            continue
        if line.startswith("--- Ende Instruktionsspur"):
            break
        if in_trace and line.strip().startswith("pc="):
            lines.append(line.strip())

    print(f"\n=== {len(lines)} trace lines loaded ===\n")

    entries = []
    for l in lines:
        d = dict(re.findall(r'(\w+)=([0-9a-fA-F]+)', l))
        entries.append({k: int(v, 16) for k, v in d.items()})

    if tail:
        entries = entries[-tail:]

    # Call/return balance. The kernel uses "move.l <target>,-(sp) / rts" as a hidden jump in
    # several places (no free register for jsr/jmp); SP drops by 4 and the rts raises it again,
    # so it is not counted as a call. Detected by a push of exactly 4 bytes right before the rts.
    call_stack = []  # expected return addresses
    anomalies = []
    annotated = []
    for i, e in enumerate(entries):
        pc = e["pc"]
        sp = e.get("sp")
        insn = mm.disasm_one(pc)
        mnem = insn.mnemonic if insn else "?"
        ops = insn.op_str if insn else ""
        label = mm.annotate(pc)
        annotated.append((i, e, label, mnem, ops))

        if is_call(mnem) and insn:
            ret_addr = pc + insn.size
            call_stack.append((ret_addr, sp, i))
        elif is_return(mnem):
            is_disguised_jump = False
            if i > 0:
                prev = annotated[i - 1]
                prev_sp = entries[i - 1].get("sp")
                if prev[3] == "move.l" and "-(a7)" in prev[4] and prev_sp is not None and sp is not None:
                    if prev_sp - sp == 4:
                        is_disguised_jump = True
            if is_disguised_jump:
                pass  # SP neutral hidden jump, no real return
            elif not call_stack:
                anomalies.append((i, "RETURN WITHOUT OPEN CALL", pc, None))
            else:
                expected_ret, call_sp, call_i = call_stack.pop()
                if i + 1 < len(entries):
                    actual_next = entries[i + 1]["pc"]
                    if actual_next != expected_ret:
                        anomalies.append((i, "RETURN MISMATCH", actual_next, expected_ret))

    print("=== open calls (never returned) at the end ===")
    for ret_addr, call_sp, call_i in call_stack[-15:]:
        print(f"  line {call_i}: expected return {mm.annotate(ret_addr)} (sp at the call=0x{call_sp:08x})")

    print(f"\n=== anomalies: {len(anomalies)} ===")
    for i, kind, actual, expected in anomalies[-20:]:
        exp_s = mm.annotate(expected) if expected is not None else "-"
        print(f"  line {i}: {kind}  is={mm.annotate(actual)}  expected={exp_s}")

    print("\n=== last 40 annotated lines ===")
    for i, e, label, mnem, ops in annotated[-40:]:
        print(f"  [{i:6d}] {label:55s} {mnem:8s} {ops}")


if __name__ == "__main__":
    main()
