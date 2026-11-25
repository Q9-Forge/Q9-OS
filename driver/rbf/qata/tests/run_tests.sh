#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         run_tests.sh
#
# Description:  Host test of the driver qata: builds the driver (../build.sh), the Musashi 68000
#               emulator and the test program qata_test, creates the test descriptor qtest_desc
#               and runs the driver against a simulated ATA device.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-25| 0.10| Initial version, test part of the former build.sh                        | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Environment:
#   Q9SDK    Q9 SDK directory (required)
#   MUSASHI  Musashi sources (default: the copy in Q9-Flux inside the SDK)
#   OUT      output directory of the tests (default: ./build)
set -e
here=$(cd "$(dirname "$0")" && pwd)
if [ -z "$Q9SDK" ]; then
    echo "Set Q9SDK to the Q9 SDK directory" >&2
    exit 1
fi
MUSASHI=${MUSASHI:-$Q9SDK/SRC/SYSTEM/Q9-Flux/Q9-Flux-68k/third_party/musashi}
OUT=${OUT:-$here/build}
driver=$here/../build/qata
tools=$here/../../../../tools
mkdir -p "$OUT/mus"

# the driver under test
OUT= sh "$here/../build.sh"

# Musashi (68000 CPU emulator) is built once: generator, opcode tables, three objects
if [ ! -f "$OUT/mus/cpu.o" ]; then
    cc -std=c99 -O2 -o "$OUT/mus/m68kmake" "$MUSASHI/m68kmake.c"
    "$OUT/mus/m68kmake" "$OUT/mus/" "$MUSASHI/m68k_in.c" > /dev/null
    cc -std=c99 -O2 -w -DM68K_EMULATE_TRACE=1 -I"$MUSASHI" -I"$OUT/mus" -c "$MUSASHI/m68kcpu.c" -o "$OUT/mus/cpu.o"
    cc -std=c99 -O2 -w -I"$MUSASHI" -c "$MUSASHI/softfloat/softfloat.c" -o "$OUT/mus/sf.o"
    cc -std=c99 -O2 -w -I"$MUSASHI" -I"$OUT/mus" -c "$OUT/mus/m68kops.c" -o "$OUT/mus/ops.o"
fi

# test program and the descriptor with the port of the simulated device
cc -std=c99 -w -I"$MUSASHI" -o "$OUT/qata_test" "$here/qata_test.c" "$OUT/mus/cpu.o" "$OUT/mus/sf.o" "$OUT/mus/ops.o"
python3 "$tools/mkdesc.py" qtest qata port=0x00F00000 devcon=000100000000000000000000 -o "$OUT/qtest_desc"
"$OUT/qata_test" "$driver" "$OUT/qtest_desc"
