#!/bin/sh
# Build the freestanding Q9 ARM64 bootstrap with Clang and LLVM's ELF linker.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
out=${1:-"$here/build"}
mkdir -p "$out"
out=$(CDPATH= cd -- "$out" && pwd)
PATH="/opt/homebrew/opt/llvm/bin:/usr/local/opt/llvm/bin:/opt/homebrew/bin:$PATH"
if [ -n "${Q9A_CC:-}" ]; then
    cc=$Q9A_CC
elif [ "$(uname -s)" = Darwin ]; then
    cc=$(xcrun --find clang)
else
    cc=clang
fi
ld=${Q9A_LD:-ld.lld}
common="$here/../../core"
case "${Q9A_VARIANT:-console}" in
    console) defs= ;;
    test) defs=-DQ9A_TEST ;;
    *) echo "Q9A_VARIANT must be console or test" >&2; exit 2 ;;
esac
kernel_script="$here/kernel.ld"
boot_script="$here/boot/boot.ld"
case "${Q9A_BOARD:-virt}" in
    virt)
        export Q9A_BOOT_SOURCE=${Q9A_BOOT_SOURCE:-memory}
        case "$Q9A_BOOT_SOURCE" in
            memory) defs="$defs -DQ9A_RAW_BOOT=1" ;;
            embedded) ;;
            *) echo "QEMU Q9A_BOOT_SOURCE must be memory or embedded" >&2; exit 2 ;;
        esac ;;
    pi400)
        defs="$defs -DQ9A_BOARD_PI400=1 -DQ9A_PI_RECOVERY=${Q9A_PI_RECOVERY:-0} -DQ9A_PI_DEBUG=${Q9A_PI_DEBUG:-0}"
        export Q9A_BOOT_SOURCE=${Q9A_BOOT_SOURCE:-sd}
        case "$Q9A_BOOT_SOURCE" in
            sd)
                defs="$defs -DQ9A_SD_BOOT=1"
                export Q9A_RESIDENT_COMMANDS=${Q9A_RESIDENT_COMMANDS:-core}
                Q9A_MMU=${Q9A_MMU:-identity} ;;
            embedded) export Q9A_RESIDENT_COMMANDS=${Q9A_RESIDENT_COMMANDS:-core} ;;
            *) echo "Q9A_BOOT_SOURCE must be sd or embedded" >&2; exit 2 ;;
        esac
        export Q9A_INIT_CONFIG=${Q9A_INIT_CONFIG:-"$here/pi400/native/init.json"}
        export Q9A_TERM_CONFIG=${Q9A_TERM_CONFIG:-"$here/pi400/native/term.json"}
        sed -e 's/0x40100000/0x00080000/g' -e 's/0x40300000/0x00200000/g' "$here/boot/boot.ld" > "$out/boot-pi.ld"
        boot_script="$out/boot-pi.ld"
        if [ "${Q9A_MMU:-off}" = identity ] && [ "$Q9A_BOOT_SOURCE" != sd ]; then
            echo "Pi identity MMU requires the SD module placement layout" >&2; exit 2
        fi ;;
    *) echo "Q9A_BOARD must be virt or pi400" >&2; exit 2 ;;
esac
case "${Q9A_MMU:-off}" in
    off) ;;
    identity)
        defs="$defs -DQ9A_IDENTITY_MMU=1"
        ;;
    *) echo "Q9A_MMU must be off or identity" >&2; exit 2 ;;
esac
kernel_defs=
if [ "${Q9A_VARIANT:-console}" = test ]; then kernel_defs=-DQ9A_TEST; fi
if [ "${Q9_BOOT_TIMING:-0}" = 1 ]; then
    defs="$defs -DQ9_BOOT_TIMING=1"
    kernel_defs="$kernel_defs -DQ9_BOOT_TIMING=1"
fi
python3 "$here/tools_build_modules.py" "$out" "$cc" "$ld"
# Reuse Q9's existing arena, module validation and directory implementations.
shared=$(cat "$common/sources.txt")
set -- "$here/../../native/main.c" "$here/../../native/runtime.c" "$here/arch.c" "$here/context.S" "$here/entry.S" "$here/../../native/kernel_header.S"
for name in $shared; do set -- "$@" "$common/$name.c"; done
for source do
    name=$(basename "$source"); name=${name%.*}
    "$cc" --target=aarch64-none-elf -mcpu=cortex-a72 -std=c11 -O2 -g \
        -ffreestanding -fno-builtin -fno-stack-protector -fpie -fvisibility=hidden -fno-jump-tables \
        $kernel_defs -DQ9X_MODULE_SYNC=0xFF79U -mgeneral-regs-only -mstrict-align -Wall -Wextra -Werror -I"$common" -I"$here/../../native" -I"$here" -I"$here/../../../include" \
        -c "$source" -o "$out/$name.o"
done
# Paths are passed as distinct arguments, including workspaces with spaces.
set --
for name in main runtime arch context entry kernel_header $shared; do
    set -- "$@" "$out/$name.o"
done
"$ld" -m aarch64elf --emit-relocs --no-relax -T "$kernel_script" --build-id=none \
    -o "$out/q9arm64.elf" "$@"
echo "Built $out/q9arm64.elf"

python3 "$here/tools_build_kernel.py" "$out"
if [ "$Q9A_BOOT_SOURCE" != embedded ]; then
    python3 "$here/tools_build_bootfile.py" "$out"
fi
if [ "$Q9A_BOOT_SOURCE" = memory ]; then
    python3 - "$out" <<'PYBOOT'
from pathlib import Path
import sys
out=Path(sys.argv[1])
(out/'bootfile.S').write_text('.section .bootfile,"a"\n.global q9boot_file, q9boot_file_end\nq9boot_file:\n.incbin "'+str(out/'q9boot')+'"\nq9boot_file_end:\n')
PYBOOT
    sed -e 's/__boot_stack_top < 0x40300000/__boot_stack_top < 0x40200000/' -e '/\/DISCARD\//i\
    .bootfile 0x40900000 : { KEEP(*(.bootfile)) }' "$boot_script" > "$out/boot-memory.ld"
    boot_script="$out/boot-memory.ld"
    set -- "$here/boot/entry.S" "$here/boot/loader.c" "$out/bootfile.S"
elif [ "$Q9A_BOOT_SOURCE" = sd ]; then
    # The bootstrap has no embedded modules and must leave the kernel's
    # 1..2 MiB module placement area untouched.
    sed 's/__boot_stack_top < 0x00200000/__boot_stack_top < 0x00100000/' "$boot_script" > "$out/boot-sd.ld"
    boot_script="$out/boot-sd.ld"
    set -- "$here/boot/entry.S" "$here/boot/loader.c"
else
    set -- "$here/boot/entry.S" "$here/boot/loader.c" "$out/kernel_payload.S" "$out/bootmodules.S"
fi
for source in "$@"; do
    name=$(basename "$source"); name=${name%.*}
    "$cc" --target=aarch64-none-elf -mcpu=cortex-a72 -O2 -ffreestanding \
        -fno-builtin -fno-stack-protector -mgeneral-regs-only -mstrict-align \
        -Wall -Wextra -Werror $defs -c "$source" -o "$out/boot_$name.o"
done
set -- "$out/boot_entry.o" "$out/boot_loader.o" "$out/q9k_string.o"
if [ "${Q9_BOOT_TIMING:-0}" = 1 ]; then set -- "$@" "$out/arch.o"; fi
mmu_source="$here/identity_mmu.c"
if [ "${Q9A_BOARD:-virt}" = pi400 ]; then mmu_source="$here/pi400/native/identity_mmu.c"; fi
for source in "$here/boot/environment.c" "$mmu_source"; do
    name=$(basename "$source" .c)
    "$cc" --target=aarch64-none-elf -mcpu=cortex-a72 -O2 -ffreestanding -fno-builtin -mgeneral-regs-only \
        -mstrict-align -Wall -Wextra -Werror $defs -I"$common" -c "$source" -o "$out/boot_$name.o"
    set -- "$@" "$out/boot_$name.o"
done
if [ "${Q9A_BOARD:-virt}" = pi400 ]; then
    Q9_TOOLS_ROOT=${Q9_TOOLS_ROOT:-"$here/../../../../Q9-Tools"} sh "$here/pi400/native/build_platform.sh" "$out" "$cc"
    set -- "$@" "$out/pinative_memory.o" "$out/pinative_firmware.o"
else
    # virt reads QEMU's device tree with the same FDT memory parser as Pi.
    "$cc" --target=aarch64-none-elf -mcpu=cortex-a72 -std=c11 -O2 -ffreestanding -fno-builtin \
        -fno-stack-protector -mgeneral-regs-only -mstrict-align -Wall -Wextra -Werror -I"$here/boot" \
        -c "$common/fdt/memory.c" -o "$out/boot_fdt_memory.o"
    set -- "$@" "$out/boot_fdt_memory.o"
fi
if [ "${Q9A_BOOT_SOURCE:-embedded}" = embedded ]; then
    set -- "$@" "$out/boot_kernel_payload.o" "$out/boot_bootmodules.o"
elif [ "$Q9A_BOOT_SOURCE" = memory ]; then
    set -- "$@" "$out/boot_bootfile.o"
else
    sd_timing=
    if [ "${Q9_BOOT_TIMING:-0}" = 1 ]; then sd_timing=-DQ9_BOOT_TIMING=1; fi
    for source in "$here/boot/sd.c" "$here/../../../driver/block/sd/pi400/device.c" "$here/../../../driver/block/sd/common/sdhost.c" "$here/../../../manager/fatfm/vendor/ff.c" "$here/../../../manager/fatfm/string.c"; do
        name=$(basename "$source" .c)
        "$cc" --target=aarch64-none-elf -mcpu=cortex-a72 -O2 -ffreestanding -fno-builtin \
            -fno-stack-protector -mgeneral-regs-only -mstrict-align -I"$here" -I"$here/../../native" -I"$here/boot" \
            -I"$here/../../core" -I"$here/pi400/native/include" -DZEPHYR_CONFIG_OVERRIDE=fatfs_config.h $sd_timing -c "$source" -o "$out/boot_sd_$name.o"
        set -- "$@" "$out/boot_sd_$name.o"
    done
fi
if [ "${Q9A_BOARD:-virt}" = pi400 ]; then
    "$cc" --target=aarch64-none-elf -mcpu=cortex-a72 -O2 -ffreestanding -fno-builtin -mgeneral-regs-only \
        -DQ9A_PI_DEBUG=${Q9A_PI_DEBUG:-0} -c "$here/../../../driver/video/bcm/display.c" -o "$out/boot_pi_video.o"
    "$cc" --target=aarch64-none-elf -mcpu=cortex-a72 -O2 -ffreestanding -fno-builtin -mgeneral-regs-only \
        -c "$here/../../../driver/video/bcm/framebuffer.c" -o "$out/boot_pi_framebuffer.o"
    set -- "$@" "$out/boot_pi_video.o" "$out/boot_pi_framebuffer.o"
fi
"$ld" -m aarch64elf -T "$boot_script" --build-id=none -o "$out/q9boot.elf" "$@"
echo "Built $out/q9boot.elf (Q9 module boot loader)"

if [ "${Q9A_BOARD:-virt}" = pi400 ]; then
    llvm-objcopy -O binary "$out/q9boot.elf" "$out/q9pi400.img"
    echo "Built $out/q9pi400.img (Pi 400 ${Q9A_BOOT_SOURCE} bootstrap)"
    if [ "$Q9A_BOOT_SOURCE" = sd ]; then
        cp "$out/q9pi400.img" "$out/rootfs/DD/q9pi400.img"
        python3 - "$here/pi400/native" "$out" <<'PYTHON'
import sys
sys.path.insert(0, sys.argv[1])
from install_tool import plan
from verify_distribution import verify
verify('pi400', plan(sys.argv[2]))
PYTHON
    fi
    python3 "$here/pi400/native/update_tool.py" pack "$out/q9pi400.img" "$out/q9pi400.q9u"
fi
