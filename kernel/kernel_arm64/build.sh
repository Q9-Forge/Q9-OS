#!/bin/sh
# Build the freestanding Q9 ARM64 bootstrap with Clang and LLVM's ELF linker.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
out=${1:-"$here/build"}
mkdir -p "$out"
out=$(CDPATH= cd -- "$out" && pwd)
PATH="/opt/homebrew/bin:$PATH"
if [ -n "${Q9A_CC:-}" ]; then
    cc=$Q9A_CC
elif [ "$(uname -s)" = Darwin ]; then
    cc=$(xcrun --find clang)
else
    cc=clang
fi
ld=${Q9A_LD:-ld.lld}
common="$here/../kernel_x86"
case "${Q9A_VARIANT:-console}" in
    console) defs= ;;
    test) defs=-DQ9A_TEST ;;
    *) echo "Q9A_VARIANT must be console or test" >&2; exit 2 ;;
esac
kernel_script="$here/kernel.ld"
case "${Q9A_MMU:-off}" in
    off) ;;
    identity)
        defs="$defs -DQ9A_IDENTITY_MMU=1"
        # Translation tables require page-aligned BSS; keep CRC at the file/BSS boundary.
        sed 's/ALIGN(\. + 4, 16)/ALIGN(. + 4, 4096)/' "$here/kernel.ld" > "$out/kernel.ld"
        kernel_script="$out/kernel.ld" ;;
    *) echo "Q9A_MMU must be off or identity" >&2; exit 2 ;;
esac
python3 "$here/tools_build_modules.py" "$out" "$cc" "$ld"
# Reuse Q9's existing arena, module validation and directory implementations.
for source in "$here/main.c" "$here/identity_mmu.c" "$here/runtime.c" "$here/context.S" "$here/entry.S" "$here/kernel_header.S" \
    "$common/q9x86_arena.c" "$common/q9x86_module.c" "$common/q9x86_moddir.c" \
    "$common/q9x86_string.c" "$common/q9x86_initmod.c"; do
    name=$(basename "$source"); name=${name%.*}
    "$cc" --target=aarch64-none-elf -mcpu=cortex-a72 -std=c11 -O2 -g \
        -ffreestanding -fno-builtin -fno-stack-protector -fno-pic \
        $defs -DQ9X_MODULE_SYNC=0xFF79U -mgeneral-regs-only -mstrict-align -Wall -Wextra -Werror -I"$common" \
        -c "$source" -o "$out/$name.o"
done
# Paths are passed as distinct arguments, including workspaces with spaces.
set --
for name in main identity_mmu runtime context entry kernel_header q9x86_arena q9x86_module q9x86_moddir q9x86_string q9x86_initmod; do
    set -- "$@" "$out/$name.o"
done
"$ld" -m aarch64elf -T "$kernel_script" --build-id=none \
    -o "$out/q9arm64.elf" "$@"
echo "Built $out/q9arm64.elf"

python3 "$here/tools_build_kernel.py" "$out"
for source in "$here/boot/entry.S" "$here/boot/loader.c" "$out/kernel_payload.S" "$out/bootmodules.S"; do
    name=$(basename "$source"); name=${name%.*}
    "$cc" --target=aarch64-none-elf -mcpu=cortex-a72 -O2 -ffreestanding \
        -fno-builtin -fno-stack-protector -mgeneral-regs-only -mstrict-align \
        -Wall -Wextra -Werror -c "$source" -o "$out/boot_$name.o"
done
"$ld" -m aarch64elf -T "$here/boot/boot.ld" --build-id=none \
    -o "$out/q9boot.elf" "$out/boot_entry.o" "$out/boot_loader.o" "$out/boot_kernel_payload.o" "$out/boot_bootmodules.o"
echo "Built $out/q9boot.elf (Q9 module boot loader)"
