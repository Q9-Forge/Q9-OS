#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         ioman_emu_test.sh
#
# Description:  Emulator run of the own I/O manager with this kernel: kernel (sysgo start) -> test
#               build of ioman (backend "/q9t", test services $75..$77) instead of the reference
#               ioman -> ioman/tests/q9ioman_68k_emutest.a linked as "sysgo". The full trap path
#               of the kernel runs: service registration of the manager, routing of the I/O calls,
#               path table bookkeeping (bit 15) and return through carry/D1.w. The test writes its
#               lines directly to the console UART; ioman/tests/q9ioman_68k_emutest.py checks them.
#               Throw-away image; master images and the ioman tree stay unchanged (the manager is
#               built in a copy).
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
# 26-12-13| 0.11| Copy include/ next to the ioman copy (q9errno.h)                       | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: tools/ioman_emu_test.sh [atomic|development]   (default: development)
# Environment: FLUX, REFBOOT, OS9, MWOS, Q9_SDK (default: $Q9SDK), Q9M_EMU, Q9_KEEP_TEST_WORK=1
#--------------------------------------------------------------------------------------------------

set -u
VARIANT=${1:-development}
case "$VARIANT" in atomic|development) ;; *) echo "ERROR: variant must be atomic or development" >&2; exit 2 ;; esac

KDIR=$(cd "$(dirname "$0")/.." && pwd)
REPO=$(cd "$KDIR/../.." && pwd)
FLUX=${FLUX:-$(cd "$(dirname "$0")/../../.." && pwd)/../Q9-Flux/Q9-Flux-68k}
REFBOOT=${REFBOOT:-$FLUX/../.hide/OS9Boot.noprot.test}
MWOS_HOST="${MWOS:-/Volumes/SSD1TB/projects/MWOS}"
MWOS_HOST="${MWOS_HOST#Z:}"
OS9=${OS9:-$MWOS_HOST/tools/macos/bin/os9}
Q9_SDK=${Q9_SDK:-${Q9SDK:-$(cd "$(dirname "$0")/../../../../.." && pwd)}}
QTOOLS="$Q9_SDK/DEVTOOLS/MACOS_ARM64/BIN"

die() { echo "FAIL  $*"; exit 1; }
[ -x "$FLUX/build/macos/q9.exe" ] || die "emulator missing: $FLUX/build/macos/q9.exe"
[ -f "$REFBOOT" ] || die "reference boot file missing: $REFBOOT"
[ -x "$OS9" ] || die "os9 image tool missing: $OS9"
[ -x "$QTOOLS/qr68k" ] && [ -x "$QTOOLS/ql68k" ] || die "Q9 tools missing: $QTOOLS"
command -v expect >/dev/null 2>&1 || die "expect missing"

tag=$(echo "$VARIANT" | cut -c1-3)
WORK="${TMPDIR:-/tmp}/q9_iomemu_${tag}_$$"
rm -rf "$WORK"; mkdir -p "$WORK"
if [ "${Q9_KEEP_TEST_WORK:-0}" = 1 ]; then echo "KEEP_WORK=$WORK"; else trap 'rm -rf "$WORK"' EXIT; fi

# 1. Kernel (real start through the start process: manager init, chain to sysgo).
Q9M_KERNEL_VARIANT=$VARIANT Q9M_BOOT=sysgo Q9M_TRACEBOOT=${Q9M_TRACEBOOT:-1} "$KDIR/build.sh" "$WORK/kb" > "$WORK/build.log" 2>&1 \
    || { tail -8 "$WORK/build.log"; die "[$VARIANT] kernel build"; }

# 2. Test build of the manager, in a copy.
cp -R "$REPO/ioman" "$WORK/ioman-src"
cp -R "$REPO/include" "$WORK/include"     # ioman includes ../../include/q9errno.h
rm -rf "$WORK/ioman-src/build"
( cd "$WORK/ioman-src" && make module Q9_TEST_BACKEND=1 Q9_SDK="$Q9_SDK" ) > "$WORK/ioman.log" 2>&1 \
    || { tail -8 "$WORK/ioman.log"; die "manager build (test backend)"; }

# 3. Test program as "sysgo".
"$QTOOLS/qr68k" "$REPO/ioman/tests/q9ioman_68k_emutest.a" "$WORK/emutest.r" > "$WORK/emutest.log" 2>&1 \
    && "$QTOOLS/ql68k" "$WORK/emutest.r" -O="$WORK/sysgo" -n=sysgo >> "$WORK/emutest.log" 2>&1 \
    || { tail -8 "$WORK/emutest.log"; die "assemble/link the test program"; }

# 4. Image: reference boot file with our kernel; ioman and sysgo replaced.
IMG="$WORK/img.hda"
"$OS9" format -q -k -nQ9IOMEMU -bs512 -l32768 -c32 "$IMG" > "$WORK/format.log" 2>&1 || die "os9 format"
Q9_REPLACE_MODULES="$WORK/ioman-src/build/ioman $WORK/sysgo" Q9M_BUILD_DIR="$WORK/kb" \
    "$KDIR/tools/mkbootfile.sh" "$REFBOOT" "$IMG" > "$WORK/mkboot.log" 2>&1 \
    || { tail -5 "$WORK/mkboot.log"; die "mkbootfile.sh"; }
grep -q "replaced: ioman" "$WORK/mkboot.log" && grep -q "replaced: sysgo" "$WORK/mkboot.log" \
    || { cat "$WORK/mkboot.log"; die "ioman/sysgo not replaced"; }
# File with known content on /dd for the RBF section.
"$OS9" makdir "$IMG,SYS" >/dev/null 2>&1 || die "makdir SYS"
printf 'q9 rbf ok\r' > "$WORK/motd"
"$OS9" copy "$WORK/motd" "$IMG,SYS/motd" >/dev/null 2>&1 || die "copy SYS/motd"

# 5. Emulator up to the end marker, then the check.
( cd "$FLUX" && Q9_TEST_TIMEOUT="${Q9_TEST_TIMEOUT:-60}" \
    expect -f "$KDIR/tools/run_kernel_test.exp" "$FLUX" "$IMG" "done 00" "$WORK/console.log" \
    > "$WORK/expect.out" 2>&1 )
cp "$WORK/console.log" /tmp/last_ioman_emu_console.log 2>/dev/null || true
python3 "$REPO/ioman/tests/q9ioman_68k_emutest.py" "$WORK/console.log" "$VARIANT"
