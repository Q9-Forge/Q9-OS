#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the user-state programs of the Q9-System with the QCC chain and the Q9 C
#               library only: sysgo, q9sh, tsmon, login, su, tmode, xmode, mkdatmod.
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
# 26-12-17| 0.12| q9sh with -largedata (its code exceeds the 32 KB of PC-relative data;   | cla
#         |     | needs qr68 0.34 for far bsr calls, Q9-OS #111)                           |
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: sh build.sh [program ...]   (default: all programs)
# Environment:
#   Q9SDK    Q9 SDK directory (required)
#   Q9CMDS   directory with qcpp qcir qir68k qo68k qr68k ql68k (default: $Q9SDK/DEVTOOLS/MACOS_ARM64/BIN)
#   OUT      output directory (default: ./build)
# Start code q9_start.r and the library qclib.l come from $Q9SDK/Q9/68k/LIBS. Global C data is
# per process (-remotedata). su is login.c with Q9_SU, xmode is tmode.c with Q9_XMODE.
set -e
here=$(cd "$(dirname "$0")" && pwd)
if [ -z "$Q9SDK" ]; then
    echo "Set Q9SDK to the Q9 SDK directory" >&2
    exit 1
fi
Q9CMDS=${Q9CMDS:-$Q9SDK/DEVTOOLS/MACOS_ARM64/BIN}
tools=${Q9_TOOLS_ROOT:-${Q9_TOOLS:-"$here/../../Q9-Tools"}}
LIBS=$Q9SDK/Q9/68k/LIBS
DEFS=$Q9SDK/Q9/68k/DEFS/QCC
OUT=${OUT:-$here/build}
STACK=8K
mkdir -p "$OUT"

# compile <source> <name> [qir68k option] [define]: C source to relocatable file $OUT/<name>.r
compile() {
    "$Q9CMDS/qcpp" ${4:+-D$4} -I"$DEFS" -I"$here/../lib/q9rt" "$1" "$OUT/$2.i"
    "$Q9CMDS/qcir" "@$OUT/$2.i" > "$OUT/$2.ir"
    "$Q9CMDS/qir68k" "$OUT/$2.ir" "$OUT/$2.s68" -native -remotedata $3
    "$Q9CMDS/qo68k" "$OUT/$2.s68" "$OUT/$2_o.s68"
    "$Q9CMDS/qr68k" "$OUT/$2_o.s68" "$OUT/$2.r"
}

# program <name> <source> [define] [param]: links a program; param = 1 adds the argument builder
program() {     # name, source, define, with q9param (1), qir68k flags
    compile "$2" "$1" "$5" "$3"
    extra=""
    [ "$4" = 1 ] && extra="$OUT/q9param.r"
    "$Q9CMDS/ql68k" -a "$LIBS/q9_start.r" "$OUT/$1.r" $extra "$OUT/q9os.r" -l="$LIBS/qclib.l" \
        -M=$STACK -O="$OUT/$1" -n="$1" -gu=0.0
    echo "program: $OUT/$1 ($(wc -c < "$OUT/$1" | tr -d ' ') bytes)"
}

"$Q9CMDS/qr68k" "$here/../lib/q9rt/68k/q9os_68k.a" "$OUT/q9os.r"
compile "$here/../lib/q9rt/q9param.c" q9param -part

progs=${*:-"sysgo q9sh tsmon login su tmode xmode mkdatmod"}
for p in $progs; do
    case $p in
        sysgo)    program sysgo    "$here/sysgo/68k/sysgo.c"       ""       1 ;;
        q9sh)     program q9sh     "$here/q9sh/q9sh.c"         ""       1 -largedata ;;
        tsmon)    program tsmon    "$here/tsmon/68k/tsmon.c" ;;
        login)    program login    "$here/login/68k/login.c"       ""       1 ;;
        su)       program su       "$here/login/68k/login.c"       Q9_SU    1 ;;
        tmode)    program tmode    "$tools/SYSTEM/tmode/68k/tmode.c" ;;
        xmode)    program xmode    "$tools/SYSTEM/tmode/68k/tmode.c"       Q9_XMODE ;;
        mkdatmod) program mkdatmod "$tools/SYSTEM/mkdatmod/mkdatmod.c" ;;
        *)        echo "unknown program: $p" >&2; exit 1 ;;
    esac
done
