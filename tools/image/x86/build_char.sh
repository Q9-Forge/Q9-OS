#!/bin/sh
# Select the driver and its hardware binding. The module ABI is common.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../.." && pwd)
case "$1" in
    nuldrv)
        source=null/q9null.c
        start=q9_null_start
        bytes=64
        ;;
    sc16550)
        source=sc16550/sc16550.c
        start=q9a_16550_start
        bytes=8320
        irq=-DQ9_CHAR_IRQ
        ;;
    *) echo "Unknown SCF driver $1" >&2; exit 1 ;;
esac
export OUT=${OUT:-"$here/build/$1"}
export Q9X_MODULE_ENTRY="$repo/kernel/ports/x86/char_entry.S"
export Q9X_EXTRA_SOURCES="manager/scf/scf_common/char_adapter.c kernel/core/q9k_string.c"
export Q9X_GC_SECTIONS=1
exec sh "$here/build_dispatch.sh" "$repo/driver/scf" "$1" "$repo/driver/scf/$source" \
    ${irq:-} -Os -ffunction-sections -fdata-sections "-DQ9_CHAR_START=$start" "-DQ9_CHAR_BYTES=$bytes" '-DQ9_UART_BUS="uart_bus.h"'
