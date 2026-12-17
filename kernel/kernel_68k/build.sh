#!/usr/bin/env bash
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the 68k kernel module q9kernel and the test modules from tests/modules with
#               the Microware tool chain (xcc through mwos-build, r68/l68 under Wine). No C
#               runtime is linked: the assembler entry in q9m68k_entry.a starts the kernel and
#               provides the runtime symbols the compiler expects.
# Owner:        cla / afoe
# Version:      0.12
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
# 26-12-17| 0.11| Q9M_TOOLCHAIN=qcc: kernel and test modules with QCC (qcpp, qcir, qir68k   | cla
#         |     | -cpu, qo68k, qr68k -m, ql68k), no Wine and no reference installation     |
# 26-12-17| 0.12| qcc is the default; with qcc also the link map (ql68k -s=) and           | cla
#         |     | Q9M_SRCDEBUG (qcpp -lines, ql68k -g, per-file .lines at Q9M_SYMBOL_BASE) |
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: ./build.sh [output directory]   (default: ./build)
# Environment:
#   Q9M_KERNEL_VARIANT  development (default) or atomic
#   Q9M_CPU_TYPE        68000 (default), 68010, 68020, 68030, 68040, 68060, CPU32
#   Q9M_ENABLE_MMU      auto (default), 0, 1      Q9M_ENABLE_FPU  auto (default), 0, 1
#   Q9M_MMU_MODE        flat (default) or hardware
#   Q9M_BOOT            test (default: test process A) or sysgo (real start process)
#   Q9M_TRACEBOOT       1 = service trace on from the start (development kernel only)
#   Q9M_SRCDEBUG        "file.c ...": compile these files with line information and write
#                       <file>.lines maps (addresses from Q9M_SYMBOL_BASE, default 0x7100)
#   Q9M_TOOLCHAIN       qcc (default: QCC from the SDK) or mw (reference tool chain under Wine)
#   MWOS                mw only: Microware installation (default /Volumes/SSD1TB/projects/MWOS)
#   Q9M_QCC_CPU         qcc only: code generation CPU, 68020 or later (default: Q9M_CPU_TYPE if
#                       that is 68020 or later, else 68030). QCC code is about 2.6 times the size
#                       of the reference build; calls between the C files need bsr.l.
#   Q9CMDS              qcc only: directory with qcpp qcir qir68k qo68k qr68k ql68k
#                       (default $Q9SDK/DEVTOOLS/MACOS_ARM64/BIN)
#
# The build starts from a clean output directory and scans every tool output for errors, so an
# old .r can never make a broken source "build".

set -euo pipefail

OUTDIR="${1:-$(dirname "$0")/build}"
SRCDIR="$(cd "$(dirname "$0")" && pwd)"
Q9OS_ROOT="$(cd "$SRCDIR/../.." && pwd)"
MWOS_DIR="${MWOS:-/Volumes/SSD1TB/projects/MWOS}"   # the tool chain script redefines MWOS
MWOS_BIN_DOS="Z:${MWOS_DIR//\//\\}\\DOS\\BIN"
mkdir -p "$OUTDIR"
cd "$OUTDIR"

# C sources in link order. New files go to the END: the assembler entry reaches the C parts of
# the last files through pointer cells, and existing bsr distances must not move.
CFILES="q9m68k_cinit q9m68k_modcheck q9m68k_modsearch q9m68k_initext q9m68k_arena
        q9m68k_exctable q9m68k_tables q9m68k_firstproc q9m68k_moddir q9m68k_mmu q9m68k_sched
        q9m68k_procend q9m68k_procsleep q9m68k_sysmem q9m68k_debug q9m68k_ssvc q9m68k_iopath
        q9m68k_procapi q9m68k_traplink q9m68k_setsys q9m68k_date q9m68k_alarm q9m68k_clock
        q9m68k_bitmap q9m68k_blkmap q9m68k_sema q9m68k_chain q9m68k_icpt q9m68k_strap
        q9m68k_event q9m68k_nproc q9m68k_mem q9m68k_ringbuf q9m68k_trace q9m68k_dbg q9m68k_boot"
# Test modules from tests/modules.
TESTMODS="forkchild trace hellosvc chaintgt nproctgt evsigtgt icptsleep openleak trapfail
          tlinkerr dbgchild dbgtest semchild semtest alarmtest os9p2 p2test setsystest timetest
          irqtest sysdbgtest icptrte waitkid icptwait iattachsvc cmemtest uaccttest iomvtest"

rm -f ./*.r ./*.map ./*.lines ./*.i ./*.ir ./*.s68 ./*.log makefile q9kernel $TESTMODS
rm -rf srcdebug

# scan_log <mode> <what> <log>: 0 = no error message found. A narrow pattern per tool (a plain
# "error" would hit source lines in an assembler listing):
#   r68  only the counter line "Errors: <n>"
#   l68  operand size, undefined, multiply defined, "**** fatal/error"
#   mw   "exit status = <n>" of each mwos-build step and "**** fatal". Known and harmless: os9make
#        finally tries to link a program "all" (all.r / "aborted due to errors").
scan_log() {
    local mode="$1" what="$2" file="$3" pat hits
    case "$mode" in
        r68) pat='Errors: *0*[1-9]' ;;
        l68) pat='[Oo]perand size|[Uu]ndefined|[Mm]ultiply defined|\*\*\*\* (fatal|error)' ;;
        mw)  pat='exit status = *[1-9]|\*\*\*\* (fatal|error)' ;;
        *)   echo "ERROR: scan_log: unknown mode $mode" >&2; return 1 ;;
    esac
    hits=$(grep -aE "$pat" "$file" | grep -avE 'all\.r|aborted due to errors|xcc +all' | head -8) || true
    [ -z "$hits" ] && return 0
    echo "ERROR: $what reports errors:" >&2
    echo "$hits" | sed 's/^/    /' >&2
    return 1
}

# wine_tool <r68|l68> <arguments...>: runs the DOS tool under Wine, shows and scans its output.
# r68/l68 exit with 1 on errors; "|| rc=$?" keeps "set -e" from ending the script silently.
wine_tool() {
    local tool="$1" log rc
    shift
    log=$(mktemp "${TMPDIR:-/tmp}/q9build_${tool}.XXXXXX")
    rc=0
    arch -x86_64 "$WINE_BIN" "${MWOS_BIN_DOS}\\${tool}.exe" "$@" < /dev/null > "$log" 2>&1 || rc=$?
    cat "$log"
    if ! scan_log "$tool" "$tool $*" "$log"; then rc=1; fi
    rm -f "$log"
    return $rc
}

# Source checks before the build (skipped if the tools or documents are not present):
# every call of a C function from q9m68k_entry.a must be Q9M_FARCALL (bsr reaches only +-32 KB);
# scratch cells and process descriptor fields must not overlap; every Q$SetSys variable of
# q9m68k_sysglob.h must be classified.
if [ -f "$SRCDIR/tools/q9_farcall_check.py" ]; then
    python3 "$SRCDIR/tools/q9_farcall_check.py" "$SRCDIR/q9m68k_entry.a" || {
        echo "== BUILD ABORTED: bsr to a C function instead of Q9M_FARCALL =="; exit 1; }
fi
if [ -f "$SRCDIR/tools/q9_scratch_map.py" ] && [ -f "$SRCDIR/docs/KERNEL_MEMORY_MAP.md" ]; then
    python3 "$SRCDIR/tools/q9_scratch_map.py" --check --doc "$SRCDIR/docs/KERNEL_MEMORY_MAP.md" || {
        echo "== BUILD ABORTED: scratch cell map (docs/KERNEL_MEMORY_MAP.md) =="; exit 1; }
fi
if [ -f "$SRCDIR/tools/q9_procdesc_map.py" ] && [ -f "$SRCDIR/docs/KERNEL_PROCDESC.md" ]; then
    python3 "$SRCDIR/tools/q9_procdesc_map.py" --check --doc "$SRCDIR/docs/KERNEL_PROCDESC.md" || {
        echo "== BUILD ABORTED: process descriptor map (docs/KERNEL_PROCDESC.md) =="; exit 1; }
fi
if [ -f "$SRCDIR/tools/setsys_table.py" ] && [ -f "$SRCDIR/docs/KERNEL_SETSYS_VARS.md" ]; then
    python3 "$SRCDIR/tools/setsys_table.py" --check --doc "$SRCDIR/docs/KERNEL_SETSYS_VARS.md" || {
        echo "== BUILD ABORTED: Q\$SetSys variables (docs/KERNEL_SETSYS_VARS.md) =="; exit 1; }
fi

cp "$SRCDIR/../core/boot_memory.h" q9_boot_memory.h
cp "$SRCDIR"/q9m68k_entry.a "$SRCDIR"/q9m68k_*.c "$SRCDIR"/q9m68k_*.h .

TOOLCHAIN="${Q9M_TOOLCHAIN:-qcc}"
case "$TOOLCHAIN" in
    mw) source "$MWOS_DIR/tools/macos/env/os9-toolchain.sh" ;;
    qcc) ;;
    *) echo "ERROR: Q9M_TOOLCHAIN must be mw or qcc" >&2; exit 2 ;;
esac

# Kernel variant: one switch for C and assembler. development -> C "-dQ9M_DEBUG", r68
# "-a=Q9M_DEBUG=1"; atomic -> both off (r68 gets Q9M_DEBUG=0 so "ifne Q9M_DEBUG" is defined).
SRCDEBUG_OPT=""
KERNEL_VARIANT="${Q9M_KERNEL_VARIANT:-development}"
case "$KERNEL_VARIANT" in
    development)
        CDEFS="-dQ9M_KERNEL_DEVELOPMENT -dQ9M_MEMTRACE_ARENA -dQ9M_DEBUG"
        R68_VARIANT_OPT="-a=Q9M_DEBUG=1"
        ;;
    atomic)
        CDEFS="-dQ9M_KERNEL_ATOMIC"
        R68_VARIANT_OPT="-a=Q9M_DEBUG=0"
        ;;
    *)
        echo "ERROR: Q9M_KERNEL_VARIANT must be development or atomic" >&2
        exit 2
        ;;
esac

# CPU selection in one place for the compiler and every assembler module: xcc gets the Motorola
# target name, the C code additionally a Q9M_CPU_* define.
CPU_TYPE="${Q9M_CPU_TYPE:-68000}"
case "$CPU_TYPE" in
    68000) CPU_CODE=0; XCC_TARGET=68k; CPU_DEF=-dQ9M_CPU_68000; CPU_MMU=0; CPU_FPU=0 ;;
    68010) CPU_CODE=1; XCC_TARGET=010; CPU_DEF=-dQ9M_CPU_68010; CPU_MMU=0; CPU_FPU=0 ;;
    68020) CPU_CODE=2; XCC_TARGET=020; CPU_DEF=-dQ9M_CPU_68020; CPU_MMU=0; CPU_FPU=0 ;;
    68030) CPU_CODE=3; XCC_TARGET=030; CPU_DEF=-dQ9M_CPU_68030; CPU_MMU=1; CPU_FPU=0 ;;
    68040) CPU_CODE=4; XCC_TARGET=040; CPU_DEF=-dQ9M_CPU_68040; CPU_MMU=1; CPU_FPU=1 ;;
    68060) CPU_CODE=6; XCC_TARGET=060; CPU_DEF=-dQ9M_CPU_68060; CPU_MMU=1; CPU_FPU=1 ;;
    CPU32) CPU_CODE=2; XCC_TARGET=cpu32; CPU_DEF=-dQ9M_CPU_CPU32; CPU_MMU=0; CPU_FPU=0 ;;
    *)
        echo "ERROR: Q9M_CPU_TYPE must be 68000, 68010, 68020, 68030, 68040, 68060 or CPU32" >&2
        exit 2
        ;;
esac

case "${Q9M_ENABLE_MMU:-auto}" in
    auto) [ "$CPU_MMU" -eq 1 ] && MMU_DEF=-dQ9M_HAS_MMU || MMU_DEF= ;;
    1|yes|on) MMU_DEF=-dQ9M_HAS_MMU ;;
    0|no|off) MMU_DEF= ;;
    *) echo "ERROR: Q9M_ENABLE_MMU must be auto, 0 or 1" >&2; exit 2 ;;
esac
case "${Q9M_ENABLE_FPU:-auto}" in
    auto) [ "$CPU_FPU" -eq 1 ] && FPU_DEF=-dQ9M_HAS_FPU || FPU_DEF= ;;
    1|yes|on) FPU_DEF=-dQ9M_HAS_FPU ;;
    0|no|off) FPU_DEF= ;;
    *) echo "ERROR: Q9M_ENABLE_FPU must be auto, 0 or 1" >&2; exit 2 ;;
esac

MMU_MODE="${Q9M_MMU_MODE:-flat}"
case "$MMU_MODE" in
    flat)
        MMU_MODE_DEF=-dQ9M_MMU_FLAT
        ;;
    hardware)
        [ "$CPU_MMU" -eq 1 ] || {
            echo "ERROR: Q9M_MMU_MODE=hardware needs a CPU with MMU" >&2
            exit 2
        }
        MMU_MODE_DEF=-dQ9M_MMU_HARDWARE
        ;;
    *)
        echo "ERROR: Q9M_MMU_MODE must be flat or hardware" >&2
        exit 2
        ;;
esac
R68_CPU_OPT="-m${CPU_CODE}"
case "${Q9M_BOOT:-test}" in
    test) ;;
    sysgo) CDEFS="$CDEFS -dQ9M_BOOT_SYSGO" ;;
    *) echo "ERROR: Q9M_BOOT must be test or sysgo" >&2; exit 2 ;;
esac
CDEFS="$CDEFS -dQ9M_ALLOC_STANDARD -dQ9M_BOOT_STARTUP $CPU_DEF $MMU_DEF $FPU_DEF $MMU_MODE_DEF -tp=$XCC_TARGET"
MMU_STATE=off; [ -n "$MMU_DEF" ] && MMU_STATE=on
FPU_STATE=off; [ -n "$FPU_DEF" ] && FPU_STATE=on
[ "$TOOLCHAIN" = mw ] && echo "== Target CPU: $CPU_TYPE (r68 $R68_CPU_OPT, xcc -tp=$XCC_TARGET, MMU=$MMU_STATE/$MMU_MODE, FPU=$FPU_STATE) =="

# --- QCC tool chain (Q9M_TOOLCHAIN=qcc) ---------------------------------------------------------
# Same sources, defines and checks as the reference build. The C files go through qcpp, qcir,
# qir68k (-native -part, the first one with -runtime: the shared helpers tc_mul_i32 ...), qo68k
# and qr68k; a file without a function or global in this variant (q9m68k_dbg.c in the atomic
# kernel) is left out. The kernel needs no data area: QCC addresses its statics PC-relative.
# Calls between the C files are bsr.l (qir68k -cpu, from the 68020 on), the entry and the test
# modules are assembled with the CPU level of the reference build (r68 -m from Q9M_CPU_TYPE; the
# test modules come out byte-identical). _os_write of the runtime part comes from
# q9m68k_qccrt.a. Every tool stops with an exit code on an error; qcir also reports FAIL.
if [ "$TOOLCHAIN" = qcc ]; then
    Q="${Q9CMDS:-${Q9SDK:?set Q9SDK or Q9CMDS for Q9M_TOOLCHAIN=qcc}/DEVTOOLS/MACOS_ARM64/BIN}"
    for t in qcpp qcir qir68k qo68k qr68k ql68k; do
        [ -x "$Q/$t" ] || { echo "ERROR: $Q/$t missing" >&2; exit 2; }
    done
    case "$CPU_TYPE" in 68020|68030|68040|68060|CPU32) QCPU_DEF="$CPU_TYPE" ;; *) QCPU_DEF=68030 ;; esac
    QCC_CPU="${Q9M_QCC_CPU:-$QCPU_DEF}"
    case "$QCC_CPU" in
        68020) QLEVEL=2 ;; 68030) QLEVEL=3 ;; 68040) QLEVEL=4 ;; 68060) QLEVEL=6 ;;
        CPU32|cpu32) QCC_CPU=cpu32; QLEVEL=2 ;;
        *) echo "ERROR: Q9M_QCC_CPU must be 68020, 68030, 68040, 68060 or CPU32 (the kernel needs bsr.l)" >&2; exit 2 ;;
    esac
    # xcc spelling to qcpp: -dNAME -> -DNAME; the target option -tp= is the reference compiler's
    QDEFS="-D_OSK"
    for d in $CDEFS; do
        case "$d" in -d*) QDEFS="$QDEFS -D${d#-d}" ;; esac
    done
    echo "== Target CPU: $CPU_TYPE (C defines), QCC code for $QCC_CPU (qir68k -cpu=$QCC_CPU, qr68k -m$QLEVEL), MMU=$MMU_STATE/$MMU_MODE, FPU=$FPU_STATE =="
    echo "== Compile C files with QCC ($KERNEL_VARIANT variant) =="
    QOBJS=""
    rt=-runtime
    for f in $CFILES; do
        # Q9M_SRCDEBUG: "-lines" keeps the line markers; qcir turns them into @Q9SRC records
        # that qr68k puts into the debug section and ql68k -g into q9kernel.lines.
        LINES=""
        case " ${Q9M_SRCDEBUG:-} " in *" $f.c "*) LINES=-lines ;; esac
        "$Q/qcpp" $LINES $QDEFS -I. "$f.c" "$f.i" > "$f.log" 2>&1 || { cat "$f.log"; echo "ERROR: qcpp $f.c" >&2; exit 1; }
        if ! "$Q/qcir" "@$f.i" > "$f.ir" 2>> "$f.log" || grep -q '^FAIL' "$f.ir"; then
            cat "$f.log"; echo "ERROR: qcir $f.c" >&2; exit 1
        fi
        if ! grep -q '^FUNC \|^GLOBAL\|^GARRAY\|^GINIT' "$f.ir"; then
            echo "  $f.c: nothing in this variant, left out"
            continue
        fi
        "$Q/qir68k" "$f.ir" "$f.s68" -native -part $rt -cpu="$QCC_CPU" >> "$f.log" 2>&1 \
            || { cat "$f.log"; echo "ERROR: qir68k $f" >&2; exit 1; }
        "$Q/qo68k" "$f.s68" "${f}_o.s68" >> "$f.log" 2>&1 || { cat "$f.log"; echo "ERROR: qo68k $f" >&2; exit 1; }
        "$Q/qr68k" -m"$QLEVEL" "${f}_o.s68" "$f.r" >> "$f.log" 2>&1 \
            || { cat "$f.log"; echo "ERROR: qr68k $f" >&2; exit 1; }
        rt=""
        QOBJS="$QOBJS $f.r"
    done
    echo "== Assemble the entry and the runtime stub =="
    QDEBUG=0; [ "$KERNEL_VARIANT" = development ] && QDEBUG=1
    "$Q/qr68k" "$R68_CPU_OPT" -a=Q9M_DEBUG=$QDEBUG -a=Q9M_TRACEBOOT="${Q9M_TRACEBOOT:-0}" \
        q9m68k_entry.a q9m68k_entry.r || { echo "ERROR: qr68k q9m68k_entry.a" >&2; exit 1; }
    cp "$SRCDIR/q9m68k_qccrt.a" .
    "$Q/qr68k" "$R68_CPU_OPT" q9m68k_qccrt.a q9m68k_qccrt.r || { echo "ERROR: qr68k q9m68k_qccrt.a" >&2; exit 1; }
    echo "== Link (no C library, own assembler entry) =="
    # shellcheck disable=SC2086
    QLG=""
    [ -n "${Q9M_SRCDEBUG:-}" ] && QLG=-g
    "$Q/ql68k" q9m68k_entry.r $QOBJS q9m68k_qccrt.r -O=q9kernel -n=q9kernel -s=q9m68k_debug.map $QLG \
        || { echo "ERROR: ql68k" >&2; exit 1; }
    [ -s q9m68k_debug.map ] || { echo "ERROR: link map q9m68k_debug.map missing" >&2; exit 1; }
    # Q9M_SRCDEBUG: q9kernel.lines holds module offsets of every file with line information;
    # each requested file gets its own <file>.lines with run-time addresses (Q9_LINE_MAP of
    # Q9-Flux), as in the build with the reference tool chain.
    if [ -n "${Q9M_SRCDEBUG:-}" ]; then
        echo "== Write source line maps =="
        for f in $Q9M_SRCDEBUG; do
            python3 - q9kernel.lines "$f" "${Q9M_SYMBOL_BASE:-0x7100}" > "${f%.c}.lines" <<'PYLINES' || true
import sys
path, src, base = sys.argv[1], sys.argv[2], int(sys.argv[3], 0)
for line in open(path, encoding="latin-1"):
    parts = line.split()
    if len(parts) == 2 and parts[1].split(":")[0] == src:
        print(f"0x{int(parts[0], 16) + base:08x} {parts[1]}")
PYLINES
            if [ ! -s "${f%.c}.lines" ]; then
                echo "WARNING: no line records for $f" >&2
            else
                echo "  ${f%.c}.lines ($(wc -l < "${f%.c}.lines" | tr -d ' ') lines)"
            fi
        done
    fi
    gap=$(xxd -s 0x3ac -l 4 -p q9kernel)
    echo "== Layout note: bytes at file offset \$3ac = $gap (dead area target: 00000000) =="
    echo "== Done: $OUTDIR/q9kernel =="
    file q9kernel || true
    for m in $TESTMODS; do
        echo "== Build test module $m =="
        cp "$SRCDIR/tests/modules/$m.a" .
        "$Q/qr68k" "$R68_CPU_OPT" -a=Q9M_DEBUG=$QDEBUG "$m.a" "$m.r" || { echo "ERROR: qr68k $m.a" >&2; exit 1; }
        if [ "$m" = trace ]; then
            "$Q/ql68k" "$m.r" -O="$m" -s=trace.map || { echo "ERROR: ql68k $m" >&2; exit 1; }
        else
            "$Q/ql68k" "$m.r" -O="$m" || { echo "ERROR: ql68k $m" >&2; exit 1; }
        fi
    done
    for f in q9kernel $TESTMODS; do
        [ -s "$f" ] || { echo "ERROR: result $f is missing or empty" >&2; exit 1; }
    done
    echo "== BUILD OK (QCC): all results freshly built, no tool errors =="
    exit 0
fi

ROBJS=""
for f in $CFILES; do ROBJS="$ROBJS $f.r"; done
{
    echo "CFLAGS = -b -O7 -cq -cw $CDEFS $SRCDEBUG_OPT"
    echo "all:$ROBJS"
    for f in $CFILES; do echo "$f.r: $f.c"; done
} > makefile

echo "== Compile C files ($KERNEL_VARIANT variant, see q9m68k_config.h) =="
# "all" itself fails at the end (os9make tries to link a program "all"); the .r targets are done
# by then, hence "|| true" and the error scan.
mwos-build . all < /dev/null > mwbuild.log 2>&1 || true
cat mwbuild.log
scan_log mw "mwos-build (C files)" mwbuild.log || exit 1

# Q9M_SRCDEBUG: recompile single files with -g (no optimizer: every line maps to one code piece).
# The whole kernel cannot be built that way (about 40 % larger, bsr targets out of range).
if [ -n "${Q9M_SRCDEBUG:-}" ]; then
    echo "== Source debug: recompile $Q9M_SRCDEBUG with -g (unoptimized) =="
    for f in $Q9M_SRCDEBUG; do
        r="${f%.c}.r"
        rm -rf srcdebug && mkdir srcdebug
        cp ./*.h "$f" srcdebug/
        printf 'CFLAGS = -b -O7 -cq -cw %s -g\nall: %s\n%s: %s\n' "$CDEFS" "$r" "$r" "$f" > srcdebug/makefile
        ( cd srcdebug && mwos-build . all < /dev/null > mwbuild.log 2>&1 ) || true
        cat srcdebug/mwbuild.log
        scan_log mw "mwos-build -g ($f)" srcdebug/mwbuild.log || exit 1
        [ -f "srcdebug/$r" ] && cp "srcdebug/$r" "$r" || echo "ERROR: $r not built with -g" >&2
    done
fi
for f in $ROBJS; do
    [ -f "$f" ] || { echo "ERROR: $f was not built"; exit 1; }
done

echo "== Assemble the entry =="
WINE_BIN="$HOME/.local/wine-stable/Wine Stable.app/Contents/Resources/wine/bin/wine"
export WINEPREFIX="$HOME/.local/wineprefix-os9"
export WINEDEBUG=-all
wine_tool r68 \
    "$R68_CPU_OPT" "$R68_VARIANT_OPT" "-a=Q9M_TRACEBOOT=${Q9M_TRACEBOOT:-0}" -o=q9m68k_entry.r "q9m68k_entry.a" < /dev/null

echo "== Link (no C library, own assembler entry) =="
# shellcheck disable=SC2086
wine_tool l68 \
    -o=q9kernel -s=q9m68k_debug.map -f=orowoe \
    q9m68k_entry.r $ROBJS \
    < /dev/null

# Layout note: q9m68k_entry.a keeps a 12-byte dead area meant to cover module offset $3AC (file
# managers write "addq.l #1,$3ac(a4)" with A4 = kernel module base). It has moved away from $3AC
# for a long time; the kernel boots anyway because the paired addq/subq cancel out. Output only.
gap=$(xxd -s 0x3ac -l 4 -p q9kernel)
echo "== Layout note: bytes at file offset \$3ac = $gap (dead area target: 00000000) =="

if [ -n "${Q9M_SRCDEBUG:-}" ] && [ -f q9m68k_debug.map ]; then
    echo "== Write source line maps =="
    for f in $Q9M_SRCDEBUG; do
        r="${f%.c}.r"
        [ -f "$r" ] || continue
        module_offset="$(grep -A1 "psect from file: $r" q9m68k_debug.map \
            | tail -n 1 | tr -d '\r' \
            | sed -nE 's/.*C:([0-9A-Fa-f]+).*/0x\1/p')"
        if [ -z "$module_offset" ]; then
            echo "WARNING: no psect offset for $r in q9m68k_debug.map" >&2
            continue
        fi
        module_end_offset="$(python3 - q9m68k_debug.map "$r" "$module_offset" <<'PYMAP'
import re, sys
path, target, start = sys.argv[1], sys.argv[2], int(sys.argv[3], 0)
text = open(path, encoding="latin-1").read()
psects = [(name.strip(), int(code, 16)) for name, code in re.findall(
    r"psect from file:\s*(.*?)\r?\n\s*C:([0-9a-fA-F]+)", text)]
if not any(name == target and code == start for name, code in psects):
    raise SystemExit(1)
ends = [code for _, code in psects if code > start]
if ends:
    print(min(ends))
PYMAP
        )" || module_end_offset=""
        if [ -n "$module_end_offset" ]; then
            END_MAP_OPT="--end-module-offset $module_end_offset"
        else
            END_MAP_OPT=""
            echo "WARNING: no psect end for $r; line map without end mark" >&2
        fi
        # END_MAP_OPT holds only the numeric option built above (or nothing).
        # shellcheck disable=SC2086
        python3 "$SRCDIR/tools/q9rof_lines.py" "$r" \
            --base "${Q9M_SYMBOL_BASE:-0x7100}" \
            --module-offset "$module_offset" $END_MAP_OPT \
            --symbols q9m68k_debug.map --format flux \
            > "${f%.c}.lines"
        echo "  ${f%.c}.lines (module offset $module_offset, end ${module_end_offset:-open})"
    done
fi

echo "== Done: $OUTDIR/q9kernel =="
file q9kernel || true

# Test modules: each one is a single assembler file; trace also gets a symbol map.
for m in $TESTMODS; do
    echo "== Build test module $m =="
    cp "$SRCDIR/tests/modules/$m.a" .
    wine_tool r68 "$R68_CPU_OPT" "$R68_VARIANT_OPT" -o="$m.r" "$m.a" < /dev/null
    if [ "$m" = trace ]; then
        wine_tool l68 -s=trace.map -o=trace -f=orowoe trace.r < /dev/null
    else
        wine_tool l68 -o="$m" -f=orowoe "$m.r" < /dev/null
    fi
    file "$m" || true
done

for f in q9kernel $TESTMODS; do
    [ -s "$f" ] || { echo "ERROR: result $f is missing or empty" >&2; exit 1; }
done
echo "== BUILD OK: all results freshly built, no tool errors =="
