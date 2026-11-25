#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         install.sh
#
# Description:  Installs the built 68k kernel modules. System modules go to <root>/CMDS/BOOTOBJS,
#               programs to <root>/CMDS; test modules always stay in the repository under
#               build/68k/TESTS. <root> is Q9_INSTALL_ROOT if set, else $Q9SDK/Q9/68k, else
#               build/68k in the repository (with a warning).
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
# Usage: ./install.sh [build directory]   (default: ./build, as written by build.sh)
#--------------------------------------------------------------------------------------------------
set -eu

SRCDIR=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$SRCDIR/../.." && pwd)
BUILD=${1:-$SRCDIR/build}

SYSMODS="q9kernel"
PROGRAMS="trace"
TESTMODS="forkchild hellosvc chaintgt nproctgt evsigtgt iattachsvc icptsleep icptrte icptwait
          waitkid openleak trapfail tlinkerr dbgchild dbgtest semchild semtest alarmtest os9p2
          p2test setsystest timetest irqtest sysdbgtest cmemtest uaccttest iomvtest"

if [ -n "${Q9_INSTALL_ROOT:-}" ]; then
    ROOT=$Q9_INSTALL_ROOT
elif [ -n "${Q9SDK:-}" ]; then
    ROOT=$Q9SDK/Q9/68k
else
    ROOT=$REPO/build/68k
    echo "WARNING: Q9SDK is not set, installing into the repository: $ROOT" >&2
fi
TESTDIR=$REPO/build/68k/TESTS

[ -f "$BUILD/q9kernel" ] || { echo "ERROR: $BUILD/q9kernel missing, run build.sh first" >&2; exit 1; }
mkdir -p "$ROOT/CMDS/BOOTOBJS" "$ROOT/CMDS" "$TESTDIR"

# copy_mods <target directory> <module names...>: copies existing modules, reports missing ones.
copy_mods() {
    local dir=$1 m; shift
    for m in "$@"; do
        if [ -f "$BUILD/$m" ]; then cp "$BUILD/$m" "$dir/"; else echo "WARNING: $m not built" >&2; fi
    done
}

copy_mods "$ROOT/CMDS/BOOTOBJS" $SYSMODS
copy_mods "$ROOT/CMDS" $PROGRAMS
copy_mods "$TESTDIR" $TESTMODS
echo "== Installed: system modules -> $ROOT/CMDS/BOOTOBJS, programs -> $ROOT/CMDS, tests -> $TESTDIR =="
