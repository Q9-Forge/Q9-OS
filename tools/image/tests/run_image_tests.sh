#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         run_image_tests.sh
#
# Description:  Builds a minimal image with mk_minimal_image.sh and runs the emulator tests on
#               it: login/tsmon/su, bash, procedure files and scripts.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-26| 0.10| Initial version in Q9-OS                                                 | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: tools/image/tests/run_image_tests.sh [atomic|development]   (default: atomic)
# Environment: Q9SDK (required), FLUX (emulator root), Q9_KEEP_TEST_WORK=1, and the variables of
#   mk_minimal_image.sh (Q9_IOMAN, Q9_BASH, ...). The bash and script tests need bash.
# Output: "ok"/"FAIL" per test; exit 0 only if all passed.
set -u
VARIANT=${1:-atomic}
HERE=$(cd "$(dirname "$0")" && pwd)
FLUX=${FLUX:-/Volumes/SSD1TB/projects/Q9-Forge/Q9-SDK/SRC/SYSTEM/Q9-Flux/Q9-Flux-68k}
[ -n "${Q9SDK:-}" ] || { echo "FAIL  Q9SDK not set"; exit 1; }
EMU=$FLUX/build/macos/q9.exe
[ -x "$EMU" ] || { echo "FAIL  emulator missing: $EMU"; exit 1; }
WORK=$(mktemp -d "${TMPDIR:-/tmp}/q9img.XXXXXX")
if [ "${Q9_KEEP_TEST_WORK:-0}" = 1 ]; then
    echo "KEEP_WORK=$WORK"
else
    trap 'rm -rf "$WORK"' EXIT
fi

bash "$HERE/../mk_minimal_image.sh" "$WORK/min.hda" "$VARIANT" > "$WORK/image.log" 2>&1 \
    || { tail -5 "$WORK/image.log"; echo "FAIL  image build"; exit 1; }
echo "ok    image ($VARIANT)"
bad=0

#--------------------------------------------------------------------------------------------------
# Function:     check
# Description:  Runs one test on a copy of the image and prints ok or FAIL with the last message.
# Parameter:    $1 name, $2 command (gets emulator root, image and log file)
# Return:       -
#--------------------------------------------------------------------------------------------------
check() {
    local name=$1 img="$WORK/$1.hda"
    cp "$WORK/min.hda" "$img"
    ( cd "$FLUX" && $2 "$FLUX" "$img" "$WORK/$name.log" ) > "$WORK/$name.out" 2>&1
    if [ $? = 0 ]; then
        echo "ok    $name"
    else
        echo "FAIL  $name: $(grep -a -E '^[A-Z]+-TEST: ' "$WORK/$name.out" | tail -1)"
        bad=1
    fi
}
check login  "expect $HERE/login_test.exp"
if grep -q '^CMDS/bash ' "$WORK/min.hda.manifest"; then
    check bash   "expect $HERE/bash_test.exp"
    check script "bash $HERE/script_test.sh"
else
    echo "skip  bash, script (image without bash)"
fi
exit $bad
