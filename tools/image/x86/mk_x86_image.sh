#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         mk_x86_image.sh
#
# Description:  Builds a pure Q9 x86 bootable image (q9kernel.elf + bootfile + disk.img +
#               bootfile.manifest) exclusively from Q9-OS components (zero third-party/reference
#               binaries): kernel_x86 (release), init, term, n0, pipe, dd, ioman_x86, scf_x86,
#               sc16550_x86, null_x86, pipe_x86, rbf_x86, ata_x86, sysgo, q9sh, echo, mdir,
#               mfree, procs, dir, list, copy, del, makdir, and disk-resident /dd/CMDS/hello.
# Owner:        gud / afoe
# Version:      0.12
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
# 26-12-07| 0.11| Add pipeman, rbf, ata, file commands, and RBF disk.img (step 2)          | gud
# 26-12-07| 0.12| Add disk-resident ident, date, tmode, login, tsmon to disk.img (step 3)  | gud
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: sh tools/image/x86/mk_x86_image.sh [output-directory]
# Environment:
#   Q9X_VARIANT       kernel variant: release (default) or test
#   Q9X_SYSGO_PARAMS  parameter string in init for sysgo (default: "", "once" for smoke test)
#   Q9X_TRACE         set to 1 to enable failing-syscall trace in kernel_x86
set -eu

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
kernel=$repo/kernel/kernel_x86
outdir=${1:-"$here/build"}
variant=${Q9X_VARIANT:-release}
sysgo_params=${Q9X_SYSGO_PARAMS:-}

[ -d /opt/homebrew/bin ] && PATH="/opt/homebrew/bin:$PATH"
[ -d /opt/homebrew/opt/llvm/bin ] && PATH="$PATH:/opt/homebrew/opt/llvm/bin"
if [ -n "${Q9X_CC:-}" ]; then
    cc=$Q9X_CC
elif [ "$(uname -s)" = Darwin ]; then
    cc=$(xcrun --find clang)
else
    cc=clang
fi
ld=${Q9X_LD:-ld.lld}

mkdir -p "$outdir/kernel" "$outdir/ioman" "$outdir/scf" "$outdir/sc16550" \
    "$outdir/null" "$outdir/pipe" "$outdir/rbf" "$outdir/ata" "$outdir/cmds" "$outdir/cfg"

echo "=== [1/8] kernel_x86 ($variant) ==="
Q9X_VARIANT="$variant" sh "$kernel/build.sh" "$outdir/kernel" > "$outdir/kernel.log" 2>&1 \
    || { tail -20 "$outdir/kernel.log"; exit 1; }
cp "$outdir/kernel/q9kernel.elf" "$outdir/q9kernel.elf"
modfix="$outdir/kernel/q9x86_modfix"

echo "=== [2/8] ioman_x86 ==="
CC="$cc" LD="$ld" OUT="$outdir/ioman" sh "$repo/ioman/ioman_x86/build.sh"

echo "=== [3/8] scf_x86 + sc16550_x86 + null_x86 ==="
CC="$cc" LD="$ld" OUT="$outdir/scf" sh "$repo/manager/scf/scf_x86/build.sh"
CC="$cc" LD="$ld" OUT="$outdir/sc16550" sh "$repo/driver/scf/sc16550_x86/build.sh"
CC="$cc" LD="$ld" OUT="$outdir/null" sh "$repo/driver/scf/null/null_x86/build.sh"

echo "=== [4/8] pipe_x86 ==="
CC="$cc" LD="$ld" OUT="$outdir/pipe" sh "$repo/manager/pipe/pipe_x86/build.sh"

echo "=== [5/8] rbf_x86 + ata_x86 ==="
CC="$cc" LD="$ld" OUT="$outdir/rbf" sh "$repo/manager/rbf/rbf_x86/build.sh"
CC="$cc" LD="$ld" OUT="$outdir/ata" sh "$repo/driver/rbf/ata_x86/build.sh"

echo "=== [6/8] cmds/x86 (17 programs) ==="
CC="$cc" LD="$ld" OUT="$outdir/cmds" sh "$repo/cmds/x86/build.sh"

echo "=== [7/8] init + device descriptors (term, n0, pipe, dd) ==="
asflags="--target=i386-unknown-none-elf -march=i386 -I$kernel -I$kernel/tests/modules"

build_asm_mod() {
    name=$1
    src=$2
    extra=${3:-}
    # shellcheck disable=SC2086
    "$cc" $asflags $extra -c "$src" -o "$outdir/cfg/$name.o"
    "$ld" -m elf_i386 --oformat=binary --image-base=0 -Ttext=0 -e mod_start \
        -o "$outdir/cfg/$name" "$outdir/cfg/$name.o"
    "$modfix" "$outdir/cfg/$name"
}

build_asm_mod init "$here/init.S" "-DQ9X_SYSGO_PARAMS=\"$sysgo_params\""
build_asm_mod term "$here/desc_term.S"
build_asm_mod n0   "$here/desc_n0.S"
build_asm_mod pipe "$here/desc_pipe.S"
build_asm_mod dd   "$here/desc_dd.S"

bootfile="$outdir/bootfile"
manifest="$outdir/bootfile.manifest"
: > "$bootfile"
: > "$manifest"

append_mod() {
    file=$1
    src=$2
    sz=$(wc -c < "$file" | tr -d ' ')
    cat "$file" >> "$bootfile"
    printf '%-14s %7s  %s\n' "$(basename "$file")" "$sz" "$src" >> "$manifest"
}

append_mod "$outdir/cfg/init"        "tools/image/x86/init.S"
append_mod "$outdir/ioman/ioman"     "ioman/ioman_x86"
append_mod "$outdir/scf/scf"         "manager/scf/scf_x86"
append_mod "$outdir/sc16550/sc16550" "driver/scf/sc16550_x86"
append_mod "$outdir/null/null"       "driver/scf/null/null_x86"
append_mod "$outdir/pipe/pipeman"    "manager/pipe/pipe_x86"
append_mod "$outdir/rbf/rbf"         "manager/rbf/rbf_x86"
append_mod "$outdir/ata/ata"         "driver/rbf/ata_x86"
append_mod "$outdir/cfg/term"        "tools/image/x86/desc_term.S"
append_mod "$outdir/cfg/n0"          "tools/image/x86/desc_n0.S"
append_mod "$outdir/cfg/pipe"        "tools/image/x86/desc_pipe.S"
append_mod "$outdir/cfg/dd"          "tools/image/x86/desc_dd.S"
append_mod "$outdir/cmds/sysgo"      "cmds/x86/sysgo_x86.c"
append_mod "$outdir/cmds/q9sh"       "cmds/x86/q9sh_x86.c"
append_mod "$outdir/cmds/echo"       "cmds/x86/echo_x86.c"
append_mod "$outdir/cmds/mdir"       "cmds/x86/mdir_x86.c"
append_mod "$outdir/cmds/mfree"      "cmds/x86/mfree_x86.c"
append_mod "$outdir/cmds/procs"      "cmds/x86/procs_x86.c"
append_mod "$outdir/cmds/dir"        "cmds/x86/dir_x86.c"
append_mod "$outdir/cmds/list"       "cmds/x86/list_x86.c"
append_mod "$outdir/cmds/copy"       "cmds/x86/copy_x86.c"
append_mod "$outdir/cmds/del"        "cmds/x86/del_x86.c"
append_mod "$outdir/cmds/makdir"     "cmds/x86/makdir_x86.c"

echo "=== [8/8] RBF IDE disk image (disk.img with /dd/CMDS + /dd/SYS) ==="
python3 "$here/mk_rbf_disk.py" -o "$outdir/disk.img" \
    --cmd "$outdir/cmds/hello:hello" \
    --cmd "$outdir/cmds/ident:ident" \
    --cmd "$outdir/cmds/date:date" \
    --cmd "$outdir/cmds/tmode:tmode" \
    --cmd "$outdir/cmds/login:login" \
    --cmd "$outdir/cmds/tsmon:tsmon"

echo "Built pure Q9 x86 image:"
echo "  kernel:   $outdir/q9kernel.elf ($variant)"
echo "  bootfile: $bootfile ($(wc -c < "$bootfile" | tr -d ' ') bytes, 23 Q9 modules)"
echo "  disk:     $outdir/disk.img ($(wc -c < "$outdir/disk.img" | tr -d ' ') bytes, RBF)"
echo "  manifest: $manifest"
