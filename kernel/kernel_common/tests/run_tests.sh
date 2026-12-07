#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         run_tests.sh
#
# Description:  Builds and runs the kernel_common host unit tests in C89 and C11 mode, both with
#               external linkage and in header-only mode (Q9K_HEADER_ONLY), plus the no-stdint
#               fallback path (Q9K_NO_STDINT).
# Owner:        afoe / gud
# Version:      0.29
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-06| 0.10| Initial version                                                          | gud
# 26-12-06| 0.11| Add test_q9k_string suite across all six build configurations            | gud
# 26-12-06| 0.12| Add test_q9k_arena suite across all six build configurations             | gud
# 26-12-06| 0.13| Add test_q9k_errno suite across all six build configurations             | gud
# 26-12-06| 0.14| Add test_q9k_module suite across all six build configurations            | gud
# 26-12-06| 0.15| Add test_q9k_moddir suite across all six build configurations            | gud
# 26-12-06| 0.16| Add test_q9k_ringbuf suite across all six build configurations           | gud
# 26-12-06| 0.17| Add test_q9k_date suite across all six build configurations              | gud
# 26-12-06| 0.18| Add test_q9k_bitmap suite across all six build configurations            | gud
# 26-12-06| 0.19| Add test_q9k_fmt suite across all six build configurations               | gud
# 26-12-06| 0.20| Add test_q9k_time suite across all six build configurations              | gud
# 26-12-06| 0.21| Add test_q9k_sched suite across all six build configurations             | gud
# 26-12-06| 0.22| Add test_q9k_event suite across all six build configurations             | gud
# 26-12-06| 0.23| Add test_q9k_sig suite across all six build configurations               | gud
# 26-12-06| 0.24| Add test_q9k_sema suite across all six build configurations              | gud
# 26-12-06| 0.25| Add test_q9k_alarm suite across all six build configurations             | gud
# 26-12-06| 0.26| Add test_q9k_trace suite across all six build configurations             | isa
# 26-12-07| 0.27| Add test_q9k_irqtab suite across all six build configurations            | gud
# 26-12-07| 0.28| Add test_q9k_lock suite across all six build configurations              | gud
# 26-12-07| 0.29| Add test_q9k_proc suite across all six build configurations              | gud
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: sh run_tests.sh
# Environment: CC (default clang, falls back to cc)

set -eu

testdir=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
srcdir=$(CDPATH= cd -- "$testdir/.." && pwd)

if [ -n "${CC:-}" ]; then
    cc=$CC
elif command -v clang >/dev/null 2>&1; then
    cc=clang
else
    cc=cc
fi

workdir=$(mktemp -d "${TMPDIR:-/tmp}/q9k_common_tests.XXXXXX")
trap 'rm -rf "$workdir"' EXIT

common_flags="-Wall -Wextra -Werror -pedantic -I$srcdir"

run_case() {
    label=$1
    std=$2
    extra=$3
    shift 3
    bin="$workdir/test_$label"
    # shellcheck disable=SC2086
    "$cc" "$std" $common_flags $extra "$@" -o "$bin"
    "$bin"
    echo "PASS $label ($std ${extra:-default})"
}

cd "$srcdir"

run_case modcheck_c89_ext    -std=c89 ""                                tests/test_q9k_modcheck.c q9k_endian.c q9k_modcheck.c
run_case modcheck_c89_ho     -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_modcheck.c
run_case modcheck_c89_nostdi -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_modcheck.c q9k_endian.c q9k_modcheck.c
run_case modcheck_c11_ext    -std=c11 ""                                tests/test_q9k_modcheck.c q9k_endian.c q9k_modcheck.c
run_case modcheck_c11_ho     -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_modcheck.c
run_case modcheck_c11_nostdi -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_modcheck.c

run_case string_c89_ext      -std=c89 ""                                tests/test_q9k_string.c q9k_string.c
run_case string_c89_ho       -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_string.c
run_case string_c89_nostdi   -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_string.c q9k_string.c
run_case string_c11_ext      -std=c11 ""                                tests/test_q9k_string.c q9k_string.c
run_case string_c11_ho       -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_string.c
run_case string_c11_nostdi   -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_string.c

run_case arena_c89_ext       -std=c89 ""                                tests/test_q9k_arena.c q9k_arena.c
run_case arena_c89_ho        -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_arena.c
run_case arena_c89_nostdi    -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_arena.c q9k_arena.c
run_case arena_c11_ext       -std=c11 ""                                tests/test_q9k_arena.c q9k_arena.c
run_case arena_c11_ho        -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_arena.c
run_case arena_c11_nostdi    -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_arena.c

run_case errno_c89_ext       -std=c89 ""                                tests/test_q9k_errno.c
run_case errno_c89_ho        -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_errno.c
run_case errno_c89_nostdi    -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_errno.c
run_case errno_c11_ext       -std=c11 ""                                tests/test_q9k_errno.c
run_case errno_c11_ho        -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_errno.c
run_case errno_c11_nostdi    -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_errno.c

run_case module_c89_ext      -std=c89 ""                                tests/test_q9k_module.c q9k_endian.c q9k_modcheck.c q9k_string.c q9k_module.c q9k_initmod.c
run_case module_c89_ho       -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_module.c
run_case module_c89_nostdi   -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_module.c q9k_endian.c q9k_modcheck.c q9k_string.c q9k_module.c q9k_initmod.c
run_case module_c11_ext      -std=c11 ""                                tests/test_q9k_module.c q9k_endian.c q9k_modcheck.c q9k_string.c q9k_module.c q9k_initmod.c
run_case module_c11_ho       -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_module.c
run_case module_c11_nostdi   -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_module.c

run_case moddir_c89_ext      -std=c89 ""                                tests/test_q9k_moddir.c q9k_endian.c q9k_modcheck.c q9k_string.c q9k_module.c q9k_moddir.c
run_case moddir_c89_ho       -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_moddir.c
run_case moddir_c89_nostdi   -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_moddir.c q9k_endian.c q9k_modcheck.c q9k_string.c q9k_module.c q9k_moddir.c
run_case moddir_c11_ext      -std=c11 ""                                tests/test_q9k_moddir.c q9k_endian.c q9k_modcheck.c q9k_string.c q9k_module.c q9k_moddir.c
run_case moddir_c11_ho       -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_moddir.c
run_case moddir_c11_nostdi   -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_moddir.c

run_case ringbuf_c89_ext     -std=c89 ""                                tests/test_q9k_ringbuf.c q9k_ringbuf.c q9k_string.c
run_case ringbuf_c89_ho      -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_ringbuf.c
run_case ringbuf_c89_nostdi  -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_ringbuf.c q9k_ringbuf.c q9k_string.c
run_case ringbuf_c11_ext     -std=c11 ""                                tests/test_q9k_ringbuf.c q9k_ringbuf.c q9k_string.c
run_case ringbuf_c11_ho      -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_ringbuf.c
run_case ringbuf_c11_nostdi  -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_ringbuf.c

run_case date_c89_ext        -std=c89 ""                                tests/test_q9k_date.c q9k_date.c
run_case date_c89_ho         -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_date.c
run_case date_c89_nostdi     -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_date.c q9k_date.c
run_case date_c11_ext        -std=c11 ""                                tests/test_q9k_date.c q9k_date.c
run_case date_c11_ho         -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_date.c
run_case date_c11_nostdi     -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_date.c

run_case bitmap_c89_ext      -std=c89 ""                                tests/test_q9k_bitmap.c q9k_bitmap.c
run_case bitmap_c89_ho       -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_bitmap.c
run_case bitmap_c89_nostdi   -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_bitmap.c q9k_bitmap.c
run_case bitmap_c11_ext      -std=c11 ""                                tests/test_q9k_bitmap.c q9k_bitmap.c
run_case bitmap_c11_ho       -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_bitmap.c
run_case bitmap_c11_nostdi   -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_bitmap.c

run_case fmt_c89_ext         -std=c89 ""                                tests/test_q9k_fmt.c q9k_fmt.c
run_case fmt_c89_ho          -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_fmt.c
run_case fmt_c89_nostdi      -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_fmt.c q9k_fmt.c
run_case fmt_c11_ext         -std=c11 ""                                tests/test_q9k_fmt.c q9k_fmt.c
run_case fmt_c11_ho          -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_fmt.c
run_case fmt_c11_nostdi      -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_fmt.c

run_case time_c89_ext        -std=c89 ""                                tests/test_q9k_time.c q9k_time.c
run_case time_c89_ho         -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_time.c
run_case time_c89_nostdi     -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_time.c q9k_time.c
run_case time_c11_ext        -std=c11 ""                                tests/test_q9k_time.c q9k_time.c
run_case time_c11_ho         -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_time.c
run_case time_c11_nostdi     -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_time.c

run_case sched_c89_ext       -std=c89 ""                                tests/test_q9k_sched.c q9k_sched.c
run_case sched_c89_ho        -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_sched.c
run_case sched_c89_nostdi    -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_sched.c q9k_sched.c
run_case sched_c11_ext       -std=c11 ""                                tests/test_q9k_sched.c q9k_sched.c
run_case sched_c11_ho        -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_sched.c
run_case sched_c11_nostdi    -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_sched.c

run_case event_c89_ext       -std=c89 ""                                tests/test_q9k_event.c q9k_event.c
run_case event_c89_ho        -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_event.c
run_case event_c89_nostdi    -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_event.c q9k_event.c
run_case event_c11_ext       -std=c11 ""                                tests/test_q9k_event.c q9k_event.c
run_case event_c11_ho        -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_event.c
run_case event_c11_nostdi    -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_event.c

run_case sig_c89_ext         -std=c89 ""                                tests/test_q9k_sig.c q9k_sig.c
run_case sig_c89_ho          -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_sig.c
run_case sig_c89_nostdi      -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_sig.c q9k_sig.c
run_case sig_c11_ext         -std=c11 ""                                tests/test_q9k_sig.c q9k_sig.c
run_case sig_c11_ho          -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_sig.c
run_case sig_c11_nostdi      -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_sig.c

run_case sema_c89_ext        -std=c89 ""                                tests/test_q9k_sema.c q9k_sema.c q9k_sched.c
run_case sema_c89_ho         -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_sema.c
run_case sema_c89_nostdi     -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_sema.c q9k_sema.c q9k_sched.c
run_case sema_c11_ext        -std=c11 ""                                tests/test_q9k_sema.c q9k_sema.c q9k_sched.c
run_case sema_c11_ho         -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_sema.c
run_case sema_c11_nostdi     -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_sema.c

run_case alarm_c89_ext       -std=c89 ""                                tests/test_q9k_alarm.c q9k_alarm.c
run_case alarm_c89_ho        -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_alarm.c
run_case alarm_c89_nostdi    -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_alarm.c q9k_alarm.c
run_case alarm_c11_ext       -std=c11 ""                                tests/test_q9k_alarm.c q9k_alarm.c
run_case alarm_c11_ho        -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_alarm.c
run_case alarm_c11_nostdi    -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_alarm.c

run_case trace_c89_ext       -std=c89 ""                                tests/test_q9k_trace.c q9k_trace.c q9k_endian.c q9k_ringbuf.c
run_case trace_c89_ho        -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_trace.c
run_case trace_c89_nostdi    -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_trace.c q9k_trace.c q9k_endian.c q9k_ringbuf.c
run_case trace_c11_ext       -std=c11 ""                                tests/test_q9k_trace.c q9k_trace.c q9k_endian.c q9k_ringbuf.c
run_case trace_c11_ho        -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_trace.c
run_case trace_c11_nostdi    -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_trace.c

run_case irqtab_c89_ext      -std=c89 ""                                tests/test_q9k_irqtab.c q9k_irqtab.c
run_case irqtab_c89_ho       -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_irqtab.c
run_case irqtab_c89_nostdi   -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_irqtab.c q9k_irqtab.c
run_case irqtab_c11_ext      -std=c11 ""                                tests/test_q9k_irqtab.c q9k_irqtab.c
run_case irqtab_c11_ho       -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_irqtab.c
run_case irqtab_c11_nostdi   -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_irqtab.c

run_case lock_c89_ext        -std=c89 ""                                tests/test_q9k_lock.c q9k_lock.c q9k_sched.c
run_case lock_c89_ho         -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_lock.c
run_case lock_c89_nostdi     -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_lock.c q9k_lock.c q9k_sched.c
run_case lock_c11_ext        -std=c11 ""                                tests/test_q9k_lock.c q9k_lock.c q9k_sched.c
run_case lock_c11_ho         -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_lock.c
run_case lock_c11_nostdi     -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_lock.c

run_case proc_c89_ext        -std=c89 ""                                tests/test_q9k_proc.c q9k_proc.c
run_case proc_c89_ho         -std=c89 "-DQ9K_HEADER_ONLY"               tests/test_q9k_proc.c
run_case proc_c89_nostdi     -std=c89 "-DQ9K_NO_STDINT"                 tests/test_q9k_proc.c q9k_proc.c
run_case proc_c11_ext        -std=c11 ""                                tests/test_q9k_proc.c q9k_proc.c
run_case proc_c11_ho         -std=c11 "-DQ9K_HEADER_ONLY"               tests/test_q9k_proc.c
run_case proc_c11_nostdi     -std=c11 "-DQ9K_NO_STDINT -DQ9K_HEADER_ONLY" tests/test_q9k_proc.c

echo "All kernel_common host tests passed."
