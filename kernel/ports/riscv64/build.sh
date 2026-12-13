#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
out=${1:-"$here/build"}
mkdir -p "$out"
out=$(CDPATH= cd -- "$out" && pwd)
cc=${Q9R_CC:-riscv64-unknown-elf-gcc}
flags="-march=rv64ima_zicsr_zifencei -mabi=lp64 -mcmodel=medany -mno-relax -msmall-data-limit=0 -ffixed-gp -std=c11 -O2 -g -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-common -Wall -Wextra -Werror"
memory_source="$here/../../core/fdt/memory.c"
memory_include="$here/../../core/fdt"

"$cc" $flags -I"$memory_include" -I"$here/../../core" -c "$memory_source" -o "$out/fdt_memory.o"
"$cc" $flags -I"$here/../../core" -c "$here/../../core/q9k_string.c" -o "$out/q9k_string.o"

# Compile the existing 64-bit Q9 execution runtime against its CPU boundary.
# The separate kernel image/link layout is assembled with the Q9Boot stream
# integration; keeping these as objects makes ABI/compiler issues fail here.
module_sync=$(PYTHONPATH="$here/../../../tools" python3 -c 'from q9build.module_format import RISCV_MODULE_SYNC; print(hex(RISCV_MODULE_SYNC))')
kernel_flags="$flags -DQ9A_RISCV64 -DQ9X_MODULE_SYNC=${module_sync}U -fpie -fvisibility=hidden -fno-jump-tables -ffixed-s11 -I$here/../../core -I$here/../../native -I$here -I$here/../../../include"
for name in main runtime; do
    "$cc" $kernel_flags -c "$here/../../native/$name.c" -o "$out/kernel-$name.o"
done
set --
for name in $(cat "$here/../../core/sources.txt"); do
    "$cc" $kernel_flags -c "$here/../../core/$name.c" -o "$out/kernel-$name.o"
    set -- "$@" "$out/kernel-$name.o"
done
"$cc" $kernel_flags -c "$here/arch.c" -o "$out/kernel-arch.o"
"$cc" $kernel_flags -c "$here/trap.c" -o "$out/kernel-trap.o"
"$cc" $kernel_flags -c "$here/context.S" -o "$out/kernel-context.o"
"$cc" $kernel_flags -c "$here/kernel_entry.S" -o "$out/kernel-entry.o"
"$cc" $kernel_flags -c "$here/../../native/kernel_header.S" -o "$out/kernel-header.o"
echo "Compiled shared 64-bit Q9 runtime for RV64"
echo "Compiled native C 16550 IOMan driver for RV64"
"$cc" -nostdlib -Wl,--build-id=none -Wl,-T,"$here/kernel.ld" \
    "$out/kernel-header.o" "$out/kernel-entry.o" "$out/kernel-main.o" "$out/kernel-runtime.o" \
    "$@" "$out/kernel-arch.o" \
    "$out/kernel-trap.o" "$out/kernel-context.o" -o "$out/kernel.elf"
echo "Linked RV64 Q9 kernel image $out/kernel.elf"
python3 "$here/package_kernel.py" "$out"
python3 "$here/build_modules.py" "$out"
boot_count=$(python3 -c 'import json,sys; print(len(json.load(open(sys.argv[1]))))' "$out/bootmodules.json")
cat >"$out/kernel_payload.S" <<EOF
.section .rodata.kernel, "a"
.balign 4096
.global q9boot_kernel_mod, q9boot_kernel_mod_end
q9boot_kernel_mod:
.incbin "$out/kernel.mod"
q9boot_kernel_mod_end:
EOF
"$cc" $flags -c "$here/entry.S" -o "$out/entry.o"
"$cc" $flags -c "$here/platform.c" -o "$out/platform.o"
"$cc" $flags -I"$here/../../core" -c "$here/arch.c" -o "$out/arch.o"
"$cc" $flags -DQ9R_BOOT_MODULE_COUNT="$boot_count" -I"$memory_include" -I"$here/../../core" -c "$here/boot.c" -o "$out/boot.o"
"$cc" $flags -c "$out/kernel_payload.S" -o "$out/kernel_payload.o"
"$cc" $flags -c "$out/bootmodules.S" -o "$out/bootmodules.o"
"$cc" -nostdlib -Wl,--build-id=none -Wl,-T,"$here/q9boot.ld" \
    "$out/entry.o" "$out/platform.o" "$out/arch.o" "$out/fdt_memory.o" \
    "$out/q9k_string.o" "$out/boot.o" "$out/kernel_payload.o" "$out/bootmodules.o" -o "$out/q9riscv64.elf"
echo "Built $out/q9riscv64.elf with Q9 kernel and $boot_count core boot modules"
