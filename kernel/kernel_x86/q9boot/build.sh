#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
out=$(cd "$1" && pwd)
cc=${CC:-clang}
ld=${LD:-ld.lld}
cd "$repo"
set -- kernel/kernel_x86/q9boot/loader.c
sata=
if [ "${Q9X_USB_BOOT:-0}" = 1 ] && [ "${Q9X_RECOVERY_ONLY:-0}" != 1 ]; then
    sata=-DQ9_SATA_BOOT
    set -- "$@" kernel/kernel_x86/q9boot/sata.c driver/block/ahci/common/ahci.c \
        manager/fatfm/vendor/ff.c manager/fatfm/string.c kernel/kernel_common/q9k_string.c
fi
"$cc" --target=i386-unknown-none-elf -march=i386 -c "$here/entry.S" -o "$out/q9boot-entry.o"
objects="$out/q9boot-entry.o"
for src do
    obj="$out/q9boot-$(basename "$src" .c).o"
    opts='-Wall -Wextra -Werror'
    case "$src" in
        */ff.c|*/sata.c) opts="-include kernel/kernel_x86/q9boot/fat_readonly.h" ;;
    esac
    "$cc" --target=i386-unknown-none-elf -march=i386 -std=c11 -Os -ffreestanding \
        -fno-builtin -fno-pic -fno-stack-protector -fno-asynchronous-unwind-tables \
        -ffunction-sections -fdata-sections -mgeneral-regs-only $opts $sata \
        -DQ9X_KERNEL_RAM_SIZE="$(cat "$out/kernel/kernel.ramsize")" \
        -Ikernel/kernel_common -Ikernel/kernel_x86 -Iinclude -Idriver/block/ahci/pc \
        -Imanager/fatfm/service -Imanager/fatfm/vendor -c "$src" -o "$obj"
    objects="$objects $obj"
done
"$ld" -m elf_i386 -T "$here/link.ld" --gc-sections --build-id=none \
    -z max-page-size=0x1000 -o "$out/q9boot.elf" $objects
