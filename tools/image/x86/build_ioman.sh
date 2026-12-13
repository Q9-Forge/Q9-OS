#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../.." && pwd)
src=$repo/ioman/paramblock
export OUT=${OUT:-"$here/build/ioman"}
export Q9X_MODULE_ENTRY="$repo/kernel/ports/x86/ioman_entry.S"
export Q9X_MODULE_LAYOUT="$here/ioman.ld"
export Q9X_EXTRA_SOURCES="ioman/paramblock/q9ioman_dev.c ioman/paramblock/q9ioman_alias.c"
exec sh "$here/build_dispatch.sh" "$src" ioman "$src/q9ioman.c"
