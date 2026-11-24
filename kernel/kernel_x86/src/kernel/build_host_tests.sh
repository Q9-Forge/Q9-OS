#!/bin/sh
#
# File:        build_host_tests.sh
# Description: Build and run the host unit tests of the portable x86
#              kernel parts with the native compiler.
# Owner:       afoe
# Version:     0.2.0
# Date:        2026-11-14
#
# Edition history:
#   Ed.  Date        Who   Description
#   1    2026-11-10  afoe  Initial version (module loader test only).
#   2    2026-11-14  fbl   Header; runs all test_q9x86_*.c suites.
#   3    2026-11-15  fbl   Init module reader suite.
#
# Usage: sh build_host_tests.sh [output-directory]   (default: ./build/host)

set -eu

srcdir=$(cd "$(dirname "$0")" && pwd)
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
run_test test_q9x86_module test_q9x86_module.c q9x86_module.c
run_test test_q9x86_arena  test_q9x86_arena.c q9x86_arena.c
run_test test_q9x86_moddir test_q9x86_moddir.c q9x86_moddir.c q9x86_module.c
run_test test_q9x86_sched  test_q9x86_sched.c q9x86_sched.c q9x86_proc.c
run_test test_q9x86_misc   test_q9x86_misc.c q9x86_fmt.c q9x86_syscall.c
run_test test_q9x86_initmod test_q9x86_initmod.c q9x86_initmod.c q9x86_module.c
echo "All host tests passed."
