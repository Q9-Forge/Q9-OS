#!/bin/sh
# Standalone builds use the same module packager as the disk image.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
kernel=$repo/kernel/ports/x86
out=${OUT:-"$1/build"}
modfix="$out/q9x86_modfix"
mkdir -p "$out"
if [ -d /opt/homebrew/opt/llvm/bin ]; then
    PATH="$PATH:/opt/homebrew/opt/llvm/bin"
fi
if [ -z "${CC:-}" ] && [ "$(uname -s)" = Darwin ]; then
    CC=$(xcrun --find clang)
fi
export CC=${CC:-clang} LD=${LD:-ld.lld} Q9X_MODULE_SOURCE="$3"
if [ ! -x "$modfix" ]; then
    "${HOSTCC:-cc}" -std=c11 -DQ9X_HOSTED -I"$kernel" -I"$repo/kernel/core" -I"$repo/kernel/paramblock" \
        "$repo/tools/q9build/modfix.c" "$repo/kernel/core/q9k_module.c" -o "$modfix"
fi
src=$1 name=$2
shift 3
exec sh "$here/build_module.sh" "$src" "$name" "$out" "$modfix" \
    -I"$src" -I"$kernel/port" "$@" -fno-asynchronous-unwind-tables -fno-strict-aliasing
