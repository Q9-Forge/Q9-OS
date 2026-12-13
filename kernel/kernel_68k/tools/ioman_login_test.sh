#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         ioman_login_test.sh
#
# Description:  Full system start with the own I/O manager: builds ioman of this repository
#               (normal build, no test services) in a copy and runs tools/login_shell_test.sh
#               with it in place of the reference ioman. The manager then carries everything the
#               login test needs: console as paths 0..2, default directories, relative names,
#               Q$Load of commands from disk, file manager paths, pipes and SS_DevNm.
#               Throw-away image; the ioman tree stays unchanged.
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-26| 0.10| Initial version in Q9-OS                                                 | cla
# 26-12-13| 0.11| Copy include/ next to the ioman copy (q9errno.h)                       | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: tools/ioman_login_test.sh [atomic|development]   (default: development)
# Environment: as tools/login_shell_test.sh; Q9_SDK (default: $Q9SDK) for the Q9 tools
#--------------------------------------------------------------------------------------------------

set -u
VARIANT=${1:-development}
case "$VARIANT" in
    atomic|development) ;;
    *) echo "ERROR: variant must be atomic or development" >&2; exit 2 ;;
esac

HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../.." && pwd)
Q9_SDK=${Q9_SDK:-${Q9SDK:-$(cd "$(dirname "$0")/../../../../.." && pwd)}}

WORK="${TMPDIR:-/tmp}/q9_iomlogin_$$"
rm -rf "$WORK"; mkdir -p "$WORK"
trap 'rm -rf "$WORK"' EXIT

# Normal build of the manager, in a copy.
cp -R "$REPO/ioman" "$WORK/ioman-src"
cp -R "$REPO/include" "$WORK/include"     # ioman includes ../../include/q9errno.h
rm -rf "$WORK/ioman-src/build"
( cd "$WORK/ioman-src" && make module Q9_SDK="$Q9_SDK" ) > "$WORK/ioman.log" 2>&1 \
    || { tail -8 "$WORK/ioman.log"; echo "FAIL  manager build"; exit 1; }

# Login test with this manager. Its work directory is kept to check that the boot file really
# got the own manager (otherwise the reference ioman would pass the test unnoticed).
Q9_KEEP_TEST_WORK=1 Q9_REPLACE_MODULES="$WORK/ioman-src/build/ioman" \
    bash "$HERE/login_shell_test.sh" "$VARIANT" > "$WORK/login.out" 2>&1
rc=$?
grep -v '^KEEP_WORK=' "$WORK/login.out"
LWORK=$(sed -n 's/^KEEP_WORK=//p' "$WORK/login.out" | head -1)
if [ -n "$LWORK" ]; then
    if ! grep -q "replaced: ioman" "$LWORK/mkboot.log" 2>/dev/null; then
        echo "FAIL  [$VARIANT] boot file without the own ioman"
        rc=1
    fi
    rm -rf "$LWORK"
fi
exit $rc
