#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         test_full_image.sh
# Description:  Boots the full 68k image (tools/image/68k/mk_full_image.sh: q9rom.bin with the Q9
#               modules, disk.img) in Q9-Flux on a copy of the disk with /dd/SRC/hello.c added, and
#               checks boot from the ROM modules, commands, SYS data, manual pages, the native
#               compiler (compile and run a program) and qmake.
#               Usage: tools/image/68k/test_full_image.sh <image directory>
#               Environment: Q9_FLUX (default ../Q9-Flux beside Q9-OS), Q9_COMPILE_TIMEOUT (s, 1800)
# Owner:        afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-12| 0.10| Initial version                                                          | afoe
#---------+-----+--------------------------------------------------------------------------+------
set -u
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
IMG=$(cd "${1:?image directory}" && pwd)
FLUX=${Q9_FLUX:-$ROOT/../Q9-Flux}/Q9-Flux-68k
W=$(mktemp -d "${TMPDIR:-/tmp}/q9-68ktest.XXXXXX")
cp -c -R "$IMG/DD" "$W/DD" 2>/dev/null || cp -R "$IMG/DD" "$W/DD"
mkdir -p "$W/DD/SRC"
printf '#include <stdio.h>\n\nint main(void)\n{\n    puts("hello from native qcc");\n    return 0;\n}\n' > "$W/DD/SRC/hello.c"
python3 - "$IMG/DD.manifest" "$W/DD.manifest" <<'PY'
import sys
lines = open(sys.argv[1]).read().splitlines() + ['t SRC/hello.c 0 test']
open(sys.argv[2], 'w').write('\n'.join(lines) + '\n')
PY
python3 "$ROOT/tools/image/x86/mk_rbf_disk.py" -o "$W/disk.img" --sectors 131072 --volume Q9-68K \
    --tree "$W/DD" > /dev/null || { echo "FAIL  test disk"; exit 1; }
cat > "$W/test.exp" <<'TCL'
set timeout 60
set compile_timeout [lindex $argv 3]
log_file -noappend [lindex $argv 2]
spawn [lindex $argv 0] --rom [lindex $argv 1]/q9rom.bin --cf [lindex $argv 4]
set ok 0; set all 0
proc check {name pattern {tmo 60}} {
    global ok all timeout
    incr all
    set old $timeout; set timeout $tmo
    expect {
        -re $pattern { incr ok; puts "\nok    $name" }
        timeout      { puts "\nFAIL  $name" }
        eof          { puts "\nFAIL  $name (emulator ended)"; exit 1 }
    }
    set timeout $old
    expect -re {[$#] $} {} timeout {}
}
proc cmd {line name pattern {tmo 60}} { send -s "$line\r"; check $name $pattern $tmo }
set send_slow {1 0.02}
check "boot from the ROM modules to the shell prompt" {[$#] $} 90
cmd "mdir"                  "mdir lists the ROM modules"               {kernel.*ioman|ioman.*kernel}
cmd "dir /dd/CMDS"          "dir /dd/CMDS shows qcc and cat"            {qcc}
cmd "list /dd/SYS/motd"     "list /dd/SYS/motd"                         {Q9 Operating System}
cmd "cat /dd/SYS/errmsg"    "cat (QCC-built) shows errmsg"              {E\$PNNF}
cmd "man qsort"             "man qsort (/dd/SYS/MAN)"                   {sort}
cmd "qsort -?"              "qsort runs"                                {qsort}
cmd "qcc -o /dd/CMDS_QCC/hello /dd/SRC/hello.c" "qcc compiles on the target" {[$#] $} $compile_timeout
cmd "/dd/CMDS_QCC/hello"    "natively compiled program runs"            {hello from native qcc}
cmd "qmake -?"              "qmake runs"                                {Usage}
puts "\n$ok/$all checks passed"
send "\x1d"
expect -timeout 5 eof
exit [expr {$ok == $all ? 0 : 1}]
TCL
expect -f "$W/test.exp" "$FLUX/build/macos/q9.exe" "$IMG" "$W/console.log" "${Q9_COMPILE_TIMEOUT:-1800}" "$W/disk.img" \
    | tr -d '\r' | grep -E '^(ok|FAIL) |checks passed'
rc=${PIPESTATUS[0]}
echo "console: $W/console.log"
exit $rc
