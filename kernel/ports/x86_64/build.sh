#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
out=${1:-"$here/build"}
mkdir -p "$out"
out=$(cd "$out" && pwd)
cd "$here"
if [ -d /opt/homebrew/opt/llvm/bin ]; then PATH="/opt/homebrew/opt/llvm/bin:$PATH"; fi
pc=../../../tools/image/x86
sync=$(PYTHONPATH=../../../tools python3 -c 'from q9build.module_format import X86_64_MODULE_SYNC; print(X86_64_MODULE_SYNC)')
compile() {
    source=$1
    shift
    name=$(basename "$source")
    clang --target=x86_64-none-elf "${Q9_X64_OPT:--O2}" -std=c11 -ffreestanding -fno-builtin -fno-stack-protector \
        -fno-pic -mno-red-zone -mgeneral-regs-only -Wall -Wextra -Werror "$@" \
        -DQ9X_MODULE_SYNC=${sync}U -DQ9_PC_MAP_LIMIT=0x1000000000ULL -I. -I../x86 -I../../native -I../../core \
        -I../../../include -I"$pc" -c "$source" -o "$out/${name%.*}.o"
}
objects=""
for source in entry.S arch.c context.S "$pc/e820.c" ../../native/kernel_header.S; do
    compile "$source"
    objects="$objects ${name%.*}.o"
done
for unit in $(cat ../../core/sources.txt); do
    compile "../../core/$unit.c"
    objects="$objects $unit.o"
done
# Link the real dispatch, scheduler and IOMan interface separately from the
# test handlers. This ELF still needs sealing and packaged boot modules.
for source in boot.c ../../native/main.c ../../native/runtime.c; do
    compile "$source"
done
(cd "$out" && ld.lld -T "$here/bootstrap.ld" -o runtime.elf $objects boot.o main.o runtime.o)
python3 package.py "$out"
for source in boot.c ../../native/main.c context_test.c; do
    compile "$source" -DQ9A_TEST -DCONTEXT_TEST
done
cd "$out"
ld.lld -T "$here/bootstrap.ld" -o bootstrap.elf $objects boot.o main.o context_test.o
# Multiboot v1 starts at the 32-bit shim. All addresses in this ELF fit below 4 GiB.
llvm-objcopy -O elf32-i386 bootstrap.elf multiboot.elf
