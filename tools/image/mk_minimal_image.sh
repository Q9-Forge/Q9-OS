#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         mk_minimal_image.sh
#
# Description:  Builds a minimal CF image of the Q9-System from own parts only: 68k kernel, init
#               and device descriptors, the I/O chain (I/O manager, rbf, scf, pipeman, drivers),
#               the programs of cmds/ and the Q9-Tools utilities built with QCC; optionally the
#               QCC compiler stages and the third-party bash 1.12 port as standard shell.
# Owner:        cla / afoe
# Version:      0.12
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-26| 0.10| Initial version in Q9-OS                                                 | cla
# 26-12-06| 0.11| Replace obsolete qir68k -os9 flag with -native                           | gud
# 26-12-13| 0.12| Q9-Tools: sibling checkout, SYSTEM/<tool> with SOURCE from its q9makefile; | cla
#         |     | a missing tree stops the build instead of an image without utilities     |
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: tools/image/mk_minimal_image.sh <image> [atomic|development]   (default: atomic)
# Environment:
#   Q9SDK          Q9 SDK directory (required)
#   OS9            image tool (format, gen, makdir, copy, attr)
#   Q9_TOOLS       Q9-Tools tree (default: the checkout next to this repository, ../Q9-Tools)
#   Q9_IOMAN       I/O manager module file (default: ioman/build/ioman, built with "make module")
#   Q9_BASH        bash module (default: the bash 1.12 port in Q9-Tools; "none": q9sh everywhere)
#   Q9_QCC_SRC     Q9-QCC tree: build the compiler stages and qmake from it and put them in the
#                  image (CMDS_QCC, cc/r68/l68, qmake)
# Output: <image> and <image>.manifest (one line per file: place, size, source).
# The image contains no module of the reference system. bash 1.12 is a binary-only GNU bash port
# (N. Berzen, 1993, GPL), not own code; the manifest names it.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
IMG=${1:?image file}
VARIANT=${2:-atomic}
[ -n "${Q9SDK:-}" ] || { echo "FAIL  Q9SDK not set"; exit 1; }
OS9=${OS9:-/Volumes/SSD1TB/projects/MWOS/tools/macos/bin/os9}
Q9_TOOLS=${Q9_TOOLS:-$ROOT/../Q9-Tools}
Q9_BASH=${Q9_BASH:-$Q9_TOOLS/SYSTEM/bash_v1.12.10/bash}
Q9_IOMAN=${Q9_IOMAN:-$ROOT/ioman/build/ioman}
T=$Q9SDK/DEVTOOLS/MACOS_ARM64/BIN
QLIB=$Q9SDK/Q9/68k/LIBS
QDEFS=$Q9SDK/Q9/68k/DEFS/QCC
QCMDS=$Q9SDK/Q9/68k/CMDS_QCC
TOOL_STACK=16K               # Q9-Tools: qsort keeps 8 KB of locals
CF_PORT=0xFFFFE000           # CF interface of the Q9 board
CF_DEVCON=000100000000000000000000
W=$(mktemp -d "${TMPDIR:-/tmp}/q9min.XXXXXX")
trap 'rm -rf "$W"' EXIT
die() { echo "FAIL  $*"; exit 1; }
MAN="$IMG.manifest"
: > "$MAN"

#--------------------------------------------------------------------------------------------------
# Function:     note
# Description:  Adds a line to the manifest.
# Parameter:    $1 place in the image, $2 file, $3 source
# Return:       -
#--------------------------------------------------------------------------------------------------
note() { printf '%-28s %7s  %s\n' "$1" "$(wc -c < "$2" | tr -d ' ')" "$3" >> "$MAN"; }

# --- 1. kernel and system modules ---------------------------------------------------------------
echo "kernel ($VARIANT)"
Q9M_KERNEL_VARIANT=$VARIANT Q9M_BOOT=sysgo Q9M_TRACEBOOT=${Q9M_TRACEBOOT:-0} \
    "$ROOT/kernel/kernel_68k/build.sh" "$W/kb" > "$W/kernel.log" 2>&1 \
    || { tail -5 "$W/kernel.log"; die "kernel build"; }
[ -f "$W/kb/q9kernel" ] && [ -f "$W/kb/os9p2" ] || die "kernel build: q9kernel/os9p2 missing"

echo "I/O modules"
[ -f "$Q9_IOMAN" ] || die "I/O manager missing: $Q9_IOMAN (make -C ioman module Q9_SDK=...)"
for m in manager/scf:scf manager/rbf:rbf manager/pipe:pipeman driver/scf/sc68681:sc68681 \
         driver/scf/null:null driver/block/qata:qata; do
    d=${m%%:*}; n=${m#*:}
    OUT="$W/mod" sh "$ROOT/$d/build.sh" >> "$W/mod.log" 2>&1 || { tail -5 "$W/mod.log"; die "build $d"; }
    [ -f "$W/mod/$n" ] || die "module $n missing after $d/build.sh"
done
Q9_TOOLS_ROOT="${Q9_TOOLS_ROOT:-$Q9_TOOLS}" OUT="$W/cmds" sh "$ROOT/cmds/build.sh" > "$W/cmds.log" 2>&1 || { tail -5 "$W/cmds.log"; die "cmds"; }

echo "configuration modules"
MK="python3 $ROOT/tools/mkmod.py"
$MK init -o "$W/init" || die "init"
$MK scf term sc68681 -o "$W/term" || die "term"
$MK pipe pipe -o "$W/pipe" || die "pipe"
$MK scf nil null port=0 vector=0 irqlvl=0 eko=0 -o "$W/nil" || die "nil"
for d in dd c0; do
    python3 "$ROOT/tools/mkdesc.py" $d qata port=$CF_PORT devcon=$CF_DEVCON -o "$W/$d" || die "$d"
done

# --- 2. boot file ---------------------------------------------------------------------------------
BOOT=(
  "$W/kb/q9kernel:kernel/kernel_68k ($VARIANT, Q9M_BOOT=sysgo)"
  "$W/init:tools/mkmod.py init"
  "$W/kb/os9p2:kernel/kernel_68k (os9p2)"
  "$Q9_IOMAN:$Q9_IOMAN"
  "$W/mod/scf:manager/scf"
  "$W/mod/rbf:manager/rbf"
  "$W/mod/pipeman:manager/pipe"
  "$W/mod/sc68681:driver/scf/sc68681"
  "$W/mod/qata:driver/block/qata"
  "$W/mod/null:driver/scf/null"
  "$W/term:tools/mkmod.py scf"
  "$W/pipe:tools/mkmod.py pipe"
  "$W/nil:tools/mkmod.py scf (null driver)"
  "$W/dd:tools/mkdesc.py"
  "$W/c0:tools/mkdesc.py"
  "$W/cmds/sysgo:cmds/sysgo/68k"
)
: > "$W/boot"
for e in "${BOOT[@]}"; do
    f=${e%%:*}; src=${e#*:}
    [ -f "$f" ] || die "missing $f"
    cat "$f" >> "$W/boot"
    note "boot/$(basename "$f")" "$f" "$src"
done

# --- 3. user programs -----------------------------------------------------------------------------
#--------------------------------------------------------------------------------------------------
# Function:     build_c
# Description:  Builds a program with the QCC chain against qclib.
# Parameter:    $1 name, $2 stack, $3 data model options, then qcpp options and sources
# Return:       exit status; output $W/tools/<name>
#--------------------------------------------------------------------------------------------------
build_c() {
    local n=$1 st=$2 dm=$3 o="$W/tools/$1"
    shift 3
    "$T/qcpp" -I"$QDEFS" "$@" "$o.i" > "$o.log" 2>&1 &&
        "$T/qcir" @"$o.i" > "$o.ir" 2>>"$o.log" &&
        "$T/qir68k" "$o.ir" "$o.s68" -native $dm >> "$o.log" 2>&1 &&
        "$T/qo68k" "$o.s68" "${o}_o.s68" >> "$o.log" 2>&1 &&
        "$T/qr68k" "${o}_o.s68" "$o.r" >> "$o.log" 2>&1 &&
        "$T/ql68k" -a "$QLIB/q9_start.r" "$o.r" -l="$QLIB/qclib.l" -M="$st" -O="$o" -n="$n" \
            >> "$o.log" 2>&1 && [ -s "$o" ]
}
echo "Q9-Tools"
mkdir -p "$W/tools"
TOOLS_OK=""
TOOLS_SKIPPED=""
[ -d "$Q9_TOOLS/SYSTEM" ] || die "Q9-Tools missing: $Q9_TOOLS (set Q9_TOOLS)"
# One program per directory SYSTEM/<tool>: module name and sources from the q9makefile. Tools with
# assembler parts (*.a) need the assembler step and are left out here.
for d in "$Q9_TOOLS"/SYSTEM/*/; do
    mk="$d/q9makefile"
    [ -f "$mk" ] || continue
    n=$(sed -n 's/^MODULE *= *//p' "$mk" | head -1)
    src=$(sed -n 's/^SOURCE *= *//p' "$mk" | head -1)
    [ -n "$n" ] && [ -n "$src" ] || continue
    case " $src " in *.a\ *) TOOLS_SKIPPED="$TOOLS_SKIPPED $n"; continue;; esac
    files=""
    for f in $src; do files="$files $d$f"; done
    # shellcheck disable=SC2086 # the sources are a word list
    build_c "$n" $TOOL_STACK -remotedata -I"$Q9_TOOLS/include" -I"$d" $files \
        && TOOLS_OK="$TOOLS_OK $n" || TOOLS_SKIPPED="$TOOLS_SKIPPED $n(build)"
done
echo "  built:$TOOLS_OK"
echo "  not built:$TOOLS_SKIPPED"

QCC_FROM="Q9 SDK ($QCMDS)"
if [ -n "${Q9_QCC_SRC:-}" ]; then
    echo "QCC stages from $Q9_QCC_SRC"
    S=$Q9_QCC_SRC
    # name, stack in KB, source, qcpp option
    while read -r n st src opt; do
        build_c "$n" "${st}K" "-largedata -remotedata" $opt -I"$(dirname "$S/$src")" "$S/$src" \
            < /dev/null || { tail -5 "$W/tools/$n.log"; die "QCC stage $n"; }
    done <<'EOF'
qcpp   512  Q9-FRONTEND-C/q9-qcpp/src/qcpp.c               -D_Q9OS
qcir   1024 Q9-FRONTEND-C/q9-qcir/data/qcc_p.c
qir68k 512  Q9-BACKEND-68K/q9-qir68k/src/qcc_backend_c.cpp
qo68k  512  Q9-BACKEND-68K/q9-qo68k/src/main.c
qr68k  512  Q9-BACKEND-68K/q9-qr68k/src/qr68.c             -D_Q9OS
ql68k  512  Q9-BACKEND-68K/q9-ql68k/src/ql68.c             -D_Q9OS
qost   512  Q9-OPTIMIZER/q9-qost/src/qost.c
qcc    128  Q9-QCC/src/qcc_q9.c
EOF
    # classic names: the same objects linked as cc, r68, l68
    for e in cc:qcc:128 r68:qr68k:512 l68:ql68k:512; do
        n=${e%%:*}; r=${e#*:}; st=${r#*:}; r=${r%%:*}
        "$T/ql68k" -a "$QLIB/q9_start.r" "$W/tools/$r.r" -l="$QLIB/qclib.l" -M="${st}K" \
            -O="$W/tools/$n" -n="$n" > "$W/tools/$n.log" 2>&1 && [ -s "$W/tools/$n" ] || die "alias $n"
    done
    # qmake: qmake.c plus the platform adapter (C part without its own module header)
    if [ -f "$S/Q9-Make/src/qmake.c" ]; then
        o=$W/tools
        for u in qmake: platform_os9:-part; do
            n=${u%%:*}; po=${u#*:}
            "$T/qcpp" -D_Q9OS -I"$QDEFS" -I"$S/Q9-Make/src" "$S/Q9-Make/src/$n.c" "$o/mk_$n.i" \
                    > "$o/mk_$n.log" 2>&1 &&
                "$T/qcir" @"$o/mk_$n.i" > "$o/mk_$n.ir" 2>>"$o/mk_$n.log" &&
                "$T/qir68k" "$o/mk_$n.ir" "$o/mk_$n.s68" -native -remotedata $po >> "$o/mk_$n.log" 2>&1 &&
                "$T/qo68k" "$o/mk_$n.s68" "$o/mk_${n}_o.s68" >> "$o/mk_$n.log" 2>&1 &&
                "$T/qr68k" "$o/mk_${n}_o.s68" "$o/mk_$n.r" >> "$o/mk_$n.log" 2>&1 || die "qmake $n"
        done
        "$T/ql68k" -a "$QLIB/q9_start.r" "$o/mk_qmake.r" "$o/mk_platform_os9.r" -l="$QLIB/qclib.l" \
            -M=16K -O="$o/qmake" -n=qmake > "$o/mk_link.log" 2>&1 && [ -s "$o/qmake" ] || die "qmake"
    fi
    QCMDS=$W/tools
    QCC_FROM="$Q9_QCC_SRC"
fi

# --- 4. image -------------------------------------------------------------------------------------
echo "image $IMG"
rm -f "$IMG"
"$OS9" format -q -k -nQ9MIN -bs512 -l32768 -c32 "$IMG" > "$W/fmt.log" 2>&1 || die "format"
"$OS9" gen -e -b="$W/boot" "$IMG" > "$W/gen.log" 2>&1 || die "boot file"
for d in CMDS CMDS_QCC SYS LIBS LIBS/Q9 DEFS DEFS/Q9 TMP; do
    "$OS9" makdir "$IMG,$d" > /dev/null 2>&1 || die "makdir $d"
done

#--------------------------------------------------------------------------------------------------
# Function:     put
# Description:  Copies a file into the image (programs executable, text with CR line ends).
# Parameter:    $1 file, $2 place, $3 source, $4 "text" for a text file
# Return:       -
#--------------------------------------------------------------------------------------------------
put() {
    if [ "${4:-}" = text ]; then
        "$OS9" copy -l "$1" "$IMG,$2" > /dev/null 2>&1 || die "copy $2"
    else
        "$OS9" copy "$1" "$IMG,$2" > /dev/null 2>&1 || die "copy $2"
        "$OS9" attr -q -e -pe "$IMG,$2" > /dev/null 2>&1 || true
    fi
    note "$2" "$1" "$3"
}
for p in q9sh tsmon login su tmode xmode mkdatmod; do
    case "$p" in
        q9sh)         source_dir=cmds/q9sh ;;
        tsmon)        source_dir=cmds/tsmon/68k ;;
        login|su)     source_dir=cmds/login/68k ;;
        tmode|xmode)  source_dir=Q9-Tools/SYSTEM/tmode/68k ;;
        mkdatmod)     source_dir=Q9-Tools/SYSTEM/mkdatmod ;;
    esac
    put "$W/cmds/$p" "CMDS/$p" "$source_dir"
done
for n in $TOOLS_OK; do
    put "$W/tools/$n" "CMDS/$n" "Q9-Tools/SYSTEM/$n"
done
for n in qcpp qcir qir68k qo68k qr68k ql68k qost; do
    [ -f "$QCMDS/$n" ] && put "$QCMDS/$n" "CMDS_QCC/$n" "$QCC_FROM"
done
if [ -n "${Q9_QCC_SRC:-}" ]; then
    put "$QCMDS/qcc" CMDS_QCC/qcc "$QCC_FROM"
    for n in cc r68 l68; do
        put "$QCMDS/$n" "CMDS/$n" "$QCC_FROM, classic name"
    done
    [ -f "$QCMDS/qmake" ] && put "$QCMDS/qmake" CMDS/qmake "$Q9_QCC_SRC/Q9-Make"
fi
for f in "$QLIB"/*; do
    put "$f" "LIBS/Q9/$(basename "$f")" "Q9 SDK LIBS"
done
for f in "$QDEFS"/*; do
    [ -f "$f" ] && put "$f" "DEFS/Q9/$(basename "$f")" "Q9 SDK DEFS" text
done
[ -f "$Q9SDK/Q9/68k/SYS/qcc.conf" ] && put "$Q9SDK/Q9/68k/SYS/qcc.conf" SYS/qcc.conf "Q9 SDK SYS" text

# account and console shell: bash 1.12 if present (login passes argv and environment)
ASH=q9sh
if [ "$Q9_BASH" != none ] && [ -f "$Q9_BASH" ]; then
    put "$Q9_BASH" CMDS/bash "third-party: bash 1.12 68k port (N. Berzen 1993, GPL), $Q9_BASH"
    ASH=bash
fi
echo "  account shell: $ASH"
# accounts: name,password,group.user,priority,execution dir,data dir,program
printf 'super,q9,0.0,128,.,/dd,%s\rguest,,1.1,128,.,/dd,%s\r' "$ASH" "$ASH" > "$W/password"
put "$W/password" SYS/password "tools/image/mk_minimal_image.sh"
# startup in the syntax of the shell that sysgo picks for it
if [ "$ASH" = bash ]; then
    printf '# Q9 minimal image -- startup (bash)\r' > "$W/startup"
else
    printf '* Q9 minimal image -- startup\r' > "$W/startup"
fi
put "$W/startup" SYS/startup "tools/image/mk_minimal_image.sh"
echo "done: $IMG ($(wc -l < "$MAN" | tr -d ' ') files, manifest $MAN)"
