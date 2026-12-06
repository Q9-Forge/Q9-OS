#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         run_hosttests.sh
#
# Description:  Builds and runs every host test suite of the 68k kernel (tests/test_q9m68k_*.c)
#               with the host C compiler. Each suite includes the kernel sources it checks.
#               Usage: tests/run_hosttests.sh [-v] [pattern]
#                 -v        show the output of every suite
#                 pattern   run only suites whose name contains it
#               Environment: CC (default cc), Q9M_HOSTTEST_KEEP=1 keeps the work directory.
#               Exit code 0 = all suites passed.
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
# 26-12-06| 0.11| Pass kernel_common include path and Q9K_HEADER_ONLY to host tests        | gud
#---------+-----+--------------------------------------------------------------------------+------

set -u
TESTS=$(cd "$(dirname "$0")" && pwd)
KDIR=$(cd "$TESTS/.." && pwd)
CC=${CC:-cc}
VERBOSE=0
if [ "${1:-}" = "-v" ]; then VERBOSE=1; shift; fi
PATTERN=${1:-}

WORK=$(mktemp -d "${TMPDIR:-/tmp}/q9m68k_hosttests.XXXXXX")
if [ "${Q9M_HOSTTEST_KEEP:-0}" = 1 ]; then echo "KEEP_WORK=$WORK"; else trap 'rm -rf "$WORK"' EXIT; fi
command -v "$CC" >/dev/null 2>&1 || { echo "ERROR: compiler '$CC' not found" >&2; exit 2; }

pass=0; fail=0; failed=""
for src in "$TESTS"/test_q9m68k_*.c; do
    [ -f "$src" ] || continue
    name=$(basename "$src" .c)
    case "$name" in *"$PATTERN"*) ;; *) continue ;; esac
    exe="$WORK/$name"; log="$WORK/$name.log"
    # The debug suites check code that only the development kernel builds (-DQ9M_DEBUG).
    EXTRA=""
    case "$name" in *dbg*|*trace*|*ringbuf*) EXTRA="-DQ9M_DEBUG" ;; esac
    if ! $CC -Wall -Wextra -DQ9M_KERNEL_DEVELOPMENT -DQ9M_ALLOC_STANDARD -DQ9K_HEADER_ONLY $EXTRA \
            -I"$KDIR" -I"$KDIR/../kernel_common" \
            -o "$exe" "$src" > "$log" 2>&1; then
        echo "FAIL  $name  (compile)"
        [ "$VERBOSE" = 1 ] && tail -15 "$log" | sed 's/^/        /'
        fail=$((fail+1)); failed="$failed $name"; continue
    fi
    if ( cd "$WORK" && "$exe" ) >> "$log" 2>&1; then
        echo "ok    $name"; pass=$((pass+1))
        [ "$VERBOSE" = 1 ] && sed 's/^/        /' "$log"
    else
        echo "FAIL  $name"
        [ "$VERBOSE" = 1 ] && tail -25 "$log" | sed 's/^/        /'
        fail=$((fail+1)); failed="$failed $name"
    fi
done
echo "----"
echo "Host tests: $pass/$((pass+fail)) passed"
[ "$fail" -eq 0 ] || { echo "failed:$failed"; exit 1; }
