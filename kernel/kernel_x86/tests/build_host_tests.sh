#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         build_host_tests.sh
#
# Description:  Build and run the host unit tests of the portable x86 kernel parts with the native
#               compiler.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: sh build_host_tests.sh [output-directory]   (default: ./build/host)

set -eu

testdir=$(cd "$(dirname "$0")" && pwd)
srcdir=$(cd "$testdir/.." && pwd)
outdir=${1:-"$srcdir/build/host"}
cc=${CC:-cc}
cflags="-std=c11 -Wall -Wextra -Werror -pedantic -DQ9X_HOSTED -I$srcdir/port -I$srcdir -I$srcdir/../kernel_common -I$srcdir/../../include"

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
run_test test_q9x86_module tests/test_q9x86_module.c ../kernel_common/q9k_module.c
run_test test_q9x86_arena  tests/test_q9x86_arena.c ../kernel_common/q9k_arena.c
run_test test_q9x86_moddir tests/test_q9x86_moddir.c ../kernel_common/q9k_moddir.c ../kernel_common/q9k_module.c
run_test test_q9x86_sched  tests/test_q9x86_sched.c ../kernel_common/q9k_sched.c ../kernel_common/q9k_proc.c
run_test test_q9x86_misc   tests/test_q9x86_misc.c ../kernel_common/q9k_fmt.c ../kernel_common/q9k_syscall.c
run_test test_q9x86_initmod tests/test_q9x86_initmod.c ../kernel_common/q9k_initmod.c ../kernel_common/q9k_module.c
run_test test_boot_memory ../kernel_common/tests/boot_memory_test.c
run_test test_boot_arena ../kernel_common/tests/boot_arena_test.c ../kernel_common/q9k_arena.c
echo "All host tests passed."
