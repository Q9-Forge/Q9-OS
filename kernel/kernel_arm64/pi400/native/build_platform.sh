#!/bin/sh
# Compile native loader firmware and memory services. Hardware drivers are separate modules.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
out=$1
cc=$2
for source in "$here/../../../kernel_common/fdt/memory.c" "$here/firmware.c"; do
    name=$(basename "$source" .c)
    "$cc" --target=aarch64-none-elf -mcpu=cortex-a72 -std=c11 -O2 -g \
        -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -mgeneral-regs-only \
        -mstrict-align -DQ9A_PI_DEBUG=${Q9A_PI_DEBUG:-0} -Wall -Wextra -Werror \
        -I"$here/../.." -I"$here" -I"${Q9_TOOLS_ROOT:?}/ports/common/include" -c "$source" -o "$out/pinative_$name.o"
done
rm -f "$out/pinative_update.o" "$out/pinative_update_format.o" "$out/pinative_update_jump.o"
