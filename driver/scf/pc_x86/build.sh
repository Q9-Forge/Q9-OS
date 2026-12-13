#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
export Q9X_PIC_ENTRY="$here/entry.S"
exec sh "$here/../../../tools/image/x86/build_module.sh" "$here" scpc "$@"
