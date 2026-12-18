#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
out=$1
fix=$out/kernel/q9x86_modfix
Q9X_MODULE_ENTRY="$here/fm_entry.S" sh "$here/build_module.sh" \
    "$repo/manager/pkman/paramblock" pkman "$out/pkman" "$fix" \
    '-DFM_HEADER="q9k_osglob.h"' -DFM_STATE=128 -DFM_STACK=8192 -DFM_DISPATCH=pk_dispatch -Os
export Q9X_MODULE_ENTRY="$here/scf_entry.S"
Q9X_EXTRA_SOURCES=kernel/core/q9k_string.c sh "$here/build_module.sh" \
    "$repo/driver/scf/pkdvr" pkdvr "$out/pkdvr" "$fix" -DQ9_PKDVR -DQ9_PKDVR_CALL -DSCF_INIT=pk_driver -Os
sh "$here/build_module.sh" "$repo/driver/scf/pcrng" pcrng "$out/pcrng" "$fix" -DSCF_INIT=rng_driver -Os
