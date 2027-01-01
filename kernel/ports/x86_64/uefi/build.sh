#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
out=$(CDPATH= cd -- "${1:?Supply an x86-64 disk build directory}" && pwd)
cc=${Q9_EFI_CC:-clang}
ld=${Q9_EFI_LD:-lld-link}
case "${2:-x64}" in
    x64)
        cmp -s "$out/q9boot" "$out/rootfs/Q9X64/q9boot" || {
            echo "Build the native disk profile with Q9_X64_DISK=1 first." >&2; exit 1;
        }
        target=x86_64; machine=x64; name=q9x64; abi_flags='' ;;
    ia32)
        test -s "$out/ia32_bootstrap.bin" || {
            echo "Build the Mac Pro profile with Q9_X64_MACPRO11=1 first." >&2; exit 1;
        }
        target=i686; machine=x86; name=q9ia32; abi_flags='-mstack-alignment=16 -mstackrealign' ;;
    *) echo 'Choose x64 or ia32.' >&2; exit 2 ;;
esac
# IA32 OVMF can load at the PE preferred base. Keep it clear of Q9's low RAM.
if [ "$machine" = x86 ]; then set -- /safeseh:no /base:0x10000000; else set --; fi
target="$target-pc-windows-msvc"
flags='-std=c11 -Os -ffreestanding -fno-builtin -fno-stack-protector -mno-red-zone -mgeneral-regs-only -Wall -Wextra -Werror'
"$cc" "--target=$target" $flags $abi_flags "-DQ9_EFI_PREFERRED_WIDTH=${Q9_EFI_PREFERRED_WIDTH:-3840}" \
    "-DQ9_EFI_PREFERRED_HEIGHT=${Q9_EFI_PREFERRED_HEIGHT:-2160}" \
    -I"$here/../../x86" -I"$here/../../../../tools/image/x86" \
    -c "$here/boot.c" -o "$out/$name.obj"
"$cc" "--target=$target" \
    "-DQ9_DISK_STAGE=\"$out/usb_entry.bin\"" "-DQ9_BOOTFILE=\"$out/q9boot\"" \
    "-DQ9_BOOTSTRAP=\"$out/ia32_bootstrap.bin\"" \
    -c "$here/entry.S" -o "$out/$name-entry.obj"
"$ld" "/machine:$machine" "$@" /subsystem:efi_application /entry:efi_main /nodefaultlib \
    /timestamp:0 "/out:$out/$name.efi" "$out/$name.obj" "$out/$name-entry.obj"
