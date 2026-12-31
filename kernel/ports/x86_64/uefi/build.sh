#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
out=$(CDPATH= cd -- "${1:?Supply an x86-64 disk build directory}" && pwd)
cmp -s "$out/q9boot" "$out/rootfs/Q9X64/q9boot" || {
    echo "Build the native disk profile with Q9_X64_DISK=1 first." >&2
    exit 1
}
cc=${Q9_EFI_CC:-clang}
ld=${Q9_EFI_LD:-lld-link}
flags='--target=x86_64-pc-windows-msvc -std=c11 -Os -ffreestanding -fno-builtin -fno-stack-protector -mno-red-zone -mgeneral-regs-only -Wall -Wextra -Werror'
"$cc" $flags "-DQ9_EFI_PREFERRED_WIDTH=${Q9_EFI_PREFERRED_WIDTH:-3840}" \
    "-DQ9_EFI_PREFERRED_HEIGHT=${Q9_EFI_PREFERRED_HEIGHT:-2160}" \
    -I"$here/../../x86" -I"$here/../../../../tools/image/x86" \
    -c "$here/boot.c" -o "$out/efi.obj"
"$cc" --target=x86_64-pc-windows-msvc \
    "-DQ9_DISK_STAGE=\"$out/usb_entry.bin\"" "-DQ9_BOOTFILE=\"$out/q9boot\"" \
    -c "$here/entry.S" -o "$out/efi_entry.obj"
"$ld" /machine:x64 /subsystem:efi_application /entry:efi_main /nodefaultlib \
    /timestamp:0 "/out:$out/q9x64.efi" "$out/efi.obj" "$out/efi_entry.obj"
