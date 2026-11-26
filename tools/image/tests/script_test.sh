#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         script_test.sh
#
# Description:  Prepares a copy of a minimal image for script_test.exp: puts the q9sh test
#               scripts into /dd/SCR (CR line ends), replaces SYS/startup with startup.q9sh and
#               runs the test on the copy.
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
# Usage: script_test.sh <emulator root> <image> <log file>
# Needs: image from mk_minimal_image.sh with bash. Environment: OS9 (image tool).
# Exit:  0 all checks passed, 1 a check failed, 2 setup failed
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
SCR=$ROOT/cmds/q9sh/tests/scripts
FLUX=${1:?emulator root}
SRC=${2:?image}
LOG=${3:?log file}
OS9=${OS9:-/Volumes/SSD1TB/projects/MWOS/tools/macos/bin/os9}
IMG=$LOG.img
TMPD=$(mktemp -d)
trap 'rm -rf "$TMPD" "$IMG"' EXIT

cp "$SRC" "$IMG" || exit 2
"$OS9" makdir "$IMG,SCR" > /dev/null 2>&1
for f in "$SCR"/*; do
    n=$(basename "$f")
    case $n in startup.q9sh|README*) continue ;; esac
    tr '\n' '\r' < "$f" > "$TMPD/$n"
    "$OS9" copy -r "$TMPD/$n" "$IMG,SCR/$n" > /dev/null || exit 2
done
tr '\n' '\r' < "$SCR/startup.q9sh" > "$TMPD/startup"
"$OS9" del "$IMG,SYS/startup" > /dev/null 2>&1
"$OS9" copy -r "$TMPD/startup" "$IMG,SYS/startup" > /dev/null || exit 2
expect "$HERE/script_test.exp" "$FLUX" "$IMG" "$LOG"
