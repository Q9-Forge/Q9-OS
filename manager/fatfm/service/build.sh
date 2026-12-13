#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
export Q9X_PIC_ENTRY="$here/entry.S"
export Q9X_EXTRA_SOURCES="manager/fatfm/vendor/ff.c manager/fatfm/vendor/ffunicode.c manager/fatfm/string.c kernel/kernel_common/q9k_string.c"
exec sh "$repo/tools/image/x86/build_module.sh" "$here" fatfm "$@" -I"$here" -DFF_USE_MKFS=1 -Os
