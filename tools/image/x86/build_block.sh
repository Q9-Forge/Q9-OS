#!/bin/sh
# Package sector devices and the raw AHCI service with the same module entry.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../.." && pwd)
name=$1
bytes=64 edition=1 stack=1024
export Q9X_EXTRA_SOURCES=driver/block/common/block_adapter.c
case "$name" in
    rbata)
        src=ata/ata.c
        bytes=80
        set -- -DQ9_BLOCK_UNITS=2 -DQ9_BLOCK_BIND=q9_ata_bind ;;
    rbram)
        src=mapped/mapped.c
        edition=2
        set -- -DQ9_BLOCK_BIND=q9_mapped_bind -DQ9_MAPPED_SECTORS=4096 -DQ9_MAPPED_BASE=0x210000 ;;
    rbahci)
        src=ahci/rbahci.c
        bytes=256 stack=2048
        export Q9X_EXTRA_SOURCES=driver/block/ahci/ahci.c
        set -- -DQ9_BLOCK_KCALL -I"$repo/driver/block/ahci"
        if [ -n "${Q9_INSTALL_INCLUDE:-}" ]; then
            set -- "$@" -DQ9_INSTALL_MEDIA -I"$Q9_INSTALL_INCLUDE"
        fi ;;
    *) echo "Unknown block driver $name" >&2; exit 1 ;;
esac
export OUT=${OUT:-"$here/build/$name"}
export Q9X_MODULE_ENTRY="$repo/kernel/ports/x86/block_entry.S"
exec sh "$here/build_dispatch.sh" "$repo/driver/block" "$name" "$repo/driver/block/$src" \
    -DQ9_BLOCK_BYTES="$bytes" -DQ9_BLOCK_EDITION="$edition" -DQ9_BLOCK_STACK="$stack" "$@"
