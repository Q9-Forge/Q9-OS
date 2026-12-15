#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         run_target_test.sh
#
# Description:  Target test of the window file manager q9wm in Q9-Flux (68k, Q9 kernel): builds
#               q9wm, the test driver q9wmtd, q9kbd and wmtest, makes the descriptor g, copies the
#               full 68k image (tools/image/68k/mk_full_image.sh) with the new files on the disk,
#               boots it, loads the modules and runs "wmtest basic" and "wmtest kbd" (with q9kbd
#               reading the console terminal).
#               Usage: manager/q9wm/tests/run_target_test.sh [image directory]
#               default image: $Q9SDK/DIST/68K/Q9FLUX
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-15| 0.10| Initial version                                                          | cla
#---------+-----+--------------------------------------------------------------------------+------
# Environment: Q9SDK (required), Q9_FLUX (default ../Q9-Flux beside Q9-OS), Q9_RBF (RBF image
#              tool, default rbf on PATH or ../Q9-Tools/DEVELOPMENT/rbf/rbf), KEEP=1 keeps the
#              work directory.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
WM=$(cd "$HERE/.." && pwd)
ROOT=$(cd "$WM/../.." && pwd)
[ -n "${Q9SDK:-}" ] || { echo "FAIL  Q9SDK not set"; exit 2; }
IMG=$(cd "${1:-$Q9SDK/DIST/68K/Q9FLUX}" && pwd)
FLUX=${Q9_FLUX:-$ROOT/../Q9-Flux}/Q9-Flux-68k
RBF=${Q9_RBF:-$(command -v rbf || echo "$ROOT/../Q9-Tools/DEVELOPMENT/rbf/rbf")}
T=$Q9SDK/DEVTOOLS/MACOS_ARM64/BIN
QDEFS=$Q9SDK/Q9/68K/DEFS/QCC
QLIB=$Q9SDK/Q9/68K/LIBS
W=$(mktemp -d "${TMPDIR:-/tmp}/q9wmtest.XXXXXX")
[ "${KEEP:-0}" = 1 ] || trap 'rm -rf "$W"' EXIT
die() { echo "FAIL  $*"; exit 1; }

# --- build ---------------------------------------------------------------------------------------
OUT="$W/b" sh "$WM/build.sh" > "$W/build.log" 2>&1 || { tail -5 "$W/build.log"; die "q9wm"; }
cc_part() {     # C file, output .r, extra qir68k flags
    "$T/qcpp" -I"$QDEFS" "$1" "$W/b/x.i" && "$T/qcir" "@$W/b/x.i" > "$W/b/x.ir" \
        && "$T/qir68k" "$W/b/x.ir" "$W/b/x.s68" -native $3 && "$T/qo68k" "$W/b/x.s68" "$W/b/x_o.s68" \
        && "$T/qr68k" "$W/b/x_o.s68" "$2"
}
{
    cc_part "$HERE/q9wmtd/q9wmtd.c" "$W/b/q9wmtd.r" -part \
        && "$T/qr68k" "$HERE/q9wmtd/q9wmtd_68k_entry.a" "$W/b/q9wmtd_e.r" \
        && "$T/ql68k" "$W/b/q9wmtd_e.r" "$W/b/q9wmtd.r" -O="$W/b/q9wmtd" -n=q9wmtd -gu=0.0 \
        && "$T/qr68k" "$WM/q9kbd/q9wm_calls.a" "$W/b/calls.r" \
        && cc_part "$WM/q9kbd/q9kbd.c" "$W/b/q9kbd.r" "" \
        && "$T/ql68k" -a "$QLIB/q9_start.r" "$W/b/q9kbd.r" "$W/b/calls.r" -l="$QLIB/qclib.l" -M=16K \
            -O="$W/b/q9kbd" -n=q9kbd \
        && cc_part "$HERE/wmtest.c" "$W/b/wmtest.r" "" \
        && "$T/ql68k" -a "$QLIB/q9_start.r" "$W/b/wmtest.r" "$W/b/calls.r" -l="$QLIB/qclib.l" -M=16K \
            -O="$W/b/wmtest" -n=wmtest
} >> "$W/build.log" 2>&1 || { tail -5 "$W/build.log"; die "test driver and programs"; }
python3 "$ROOT/tools/mkmod.py" scf g q9wmtd fmgr=q9wm mode=0xb3 port=0 vector=0 irqlvl=0 prior=0 \
    echo_off=0 -o "$W/b/g" || die "descriptor g"

# --- disk ----------------------------------------------------------------------------------------
cp -c -R "$IMG/DD" "$W/DD" 2>/dev/null || cp -R "$IMG/DD" "$W/DD"
mkdir -p "$W/DD/MODS"
cp "$W/b/q9wm" "$W/b/q9wmtd" "$W/b/g" "$W/DD/MODS/"
cp "$W/b/q9kbd" "$W/b/wmtest" "$W/DD/CMDS/"
SECT=$(python3 -c 'import sys; d = open(sys.argv[1], "rb").read(0x6a); print(int.from_bytes(d[0x68:0x6a], "big") or 256)' "$IMG/disk.img")
SIZE=$(wc -c < "$IMG/disk.img" | tr -d " ")
"$RBF" create "$W/disk.img" --format os9-68k --sector-size "$SECT" --size "$SIZE" --label Q9-68K \
    --tree "$W/DD" > /dev/null || die "test disk"

# --- run -----------------------------------------------------------------------------------------
cat > "$W/test.exp" <<'TCL'
set timeout 60
log_file -noappend [lindex $argv 2]
spawn [lindex $argv 0] --rom [lindex $argv 1]/q9rom.bin --cf [lindex $argv 3]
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
}
proc prompt {} {
    expect {
        -re {[$#] $} {}
        timeout {}
    }
}
proc cmd {line name pattern {tmo 60}} { send -s "$line\r"; check $name $pattern $tmo; prompt }
set send_slow {1 0.02}
check "boot to the shell prompt" {[$#] $} 90
cmd "load /dd/MODS/q9wm /dd/MODS/q9wmtd /dd/MODS/g" "load q9wm, q9wmtd and g" {[$#] $}
cmd "iniz g"                "iniz g"                                    {[$#] $}
cmd "wmtest basic"          "wmtest basic"                              {\n0 checks failed}
cmd "wmtest setkey"         "wmtest setkey (attach and detach)"         {\n0 checks failed}
cmd "echo after"            "shell alive after setkey"                  {after}
send -s "q9kbd /g /term & wmtest kbd\r"
check "wmtest kbd asks for a line" {type a line:}
after 500
send -s "abc\r"
check "q9kbd delivers the keys to the focus window" {got \[abc\]}
check "wmtest kbd" {\n0 checks failed}
prompt
cmd "procs"                 "q9kbd has ended after detaching"           {[$#] $}
puts "\n$ok/$all checks passed"
send "\x1d"
expect -timeout 5 eof
exit [expr {$ok == $all ? 0 : 1}]
TCL
expect -f "$W/test.exp" "$FLUX/build/macos/q9.exe" "$IMG" "$W/console.log" "$W/disk.img" \
    | tr -d '\r' | grep -E '^(ok|FAIL) |checks passed|log:|entry|got'
rc=${PIPESTATUS[0]}
echo "console: $W/console.log"
exit $rc
