#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         build_host_tests.sh
#
# Description:  Build and run the host unit tests of the portable x86 kernel parts with the native
#               compiler.
# Owner:        cla / afoe
# Version:      0.12
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
# 26-12-06| 0.11| Link kernel_common primitives for module/initmod host tests              | gud
# 26-12-06| 0.12| Link kernel_common q9k_sched for test_q9x86_sched                        | gud
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: sh build_host_tests.sh [output-directory]   (default: ./build/host)

set -eu

testdir=$(cd "$(dirname "$0")" && pwd)
srcdir=$(cd "$testdir/.." && pwd)
kcommon=$(cd "$srcdir/../kernel_common" && pwd)
outdir=${1:-"$srcdir/build/host"}
cc=${CC:-cc}
cflags="-std=c11 -Wall -Wextra -Werror -pedantic -DQ9X_HOSTED -I$srcdir"

mkdir -p "$outdir"

# run_test <name> <sources...>: compile one suite and execute it.
run_test() {
    name=$1
    shift
    # shellcheck disable=SC2086
    "$cc" $cflags "$@" -o "$outdir/$name"
    "$outdir/$name"
    echo "PASS $name"
}

cd "$srcdir"
kmods="$kcommon/q9k_endian.c $kcommon/q9k_modcheck.c $kcommon/q9k_string.c"
# shellcheck disable=SC2086
run_test test_q9x86_module tests/test_q9x86_module.c q9x86_module.c $kmods
run_test test_q9x86_arena  tests/test_q9x86_arena.c q9x86_arena.c
# shellcheck disable=SC2086
run_test test_q9x86_moddir tests/test_q9x86_moddir.c q9x86_moddir.c q9x86_module.c $kmods
run_test test_q9x86_sched  tests/test_q9x86_sched.c q9x86_sched.c q9x86_proc.c "$kcommon/q9k_sched.c"
run_test test_q9x86_misc   tests/test_q9x86_misc.c q9x86_fmt.c q9x86_syscall.c
# shellcheck disable=SC2086
run_test test_q9x86_initmod tests/test_q9x86_initmod.c q9x86_initmod.c q9x86_module.c $kmods
echo "All host tests passed."
