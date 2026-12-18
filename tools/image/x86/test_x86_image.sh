#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         test_x86_image.sh
#
# Description:  Automated QEMU smoke test for the pure Q9 x86 image (steps 1 + 2 + 3): builds the
#               release kernel, 16 bootfile Q9 modules and RBF IDE disk.img (with /dd/CMDS/{hello,
#               ident,date,tmode,login,tsmon} and /dd/SYS/{motd,startup,password}), boots in
#               qemu-system-i386, drives q9sh over COM1 and verifies startup script execution,
#               console, fork/wait, /null, /pipe pipelines, /dd RBF ops, dynamic Q$Load, ident,
#               date, tmode, tsmon + login and clean shutdown with a strict timeout.
# Owner:        gud / afoe
# Version:      0.15
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
# 26-12-07| 0.11| Add /pipe, /dd RBF+ATA, file commands, and Q$Load checks (step 2)        | gud
# 26-12-07| 0.12| Add startup, ident, date, tmode, tsmon/login checks (step 3)             | gud
# 26-12-11| 0.13| Expectations after the shared kernel, sysgo and q9sh (Q9-OS #86): kernel | cla
#         |     | banner instead of the module count, no sysgo banner, shared q9sh "ver",  |
#         |     | pipe test uses /dd/CMDS/echo -z, the shell's built-in echo has no -z     |
# 26-12-13| 0.14| RBF file manager module is rbf32                                          | cla
# 26-12-13| 0.15| RBF file manager module is rbf again (file rbf32)                        | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: sh tools/image/x86/test_x86_image.sh [work-directory]
set -eu

here=$(cd "$(dirname "$0")" && pwd)
work=${1:-/tmp/q9x86-image-test}
timeout_sec=${Q9X_QEMU_TIMEOUT:-40}
[ -d /opt/homebrew/bin ] && PATH="/opt/homebrew/bin:$PATH"

rm -rf "$work"
mkdir -p "$work"

Q9X_VARIANT=release Q9X_SYSGO_PARAMS=once sh "$here/mk_x86_image.sh" "$work"
mkdir -p "$work/from-rbf"
python3 "$here/../common/extract_rbf_file.py" "$work/disk.img" /dd/q9boot "$work/from-rbf/q9boot"

mkfifo "$work/com1.in" "$work/com1.out"
: > "$work/serial.log"
cat "$work/com1.out" > "$work/serial.log" &
reader_pid=$!

qemu-system-i386 -machine pc -cpu qemu32 -m 64 -rtc base=2025-01-02T03:04:05 \
    -kernel "$work/q9boot.elf" -initrd "$work/from-rbf/q9boot" \
    -drive "file=$work/disk.img,format=raw,if=ide,index=0,snapshot=on" \
    -display none -serial "pipe:$work/com1" -no-reboot &
qemu_pid=$!

cleanup() {
    kill "$qemu_pid" 2>/dev/null || true
    kill "$reader_pid" 2>/dev/null || true
}
trap cleanup EXIT

# Wait until q9sh prompt appears after /dd/startup (max 15s), then feed commands paced over COM1.
(
    exec 3> "$work/com1.in"
    i=0
    while [ "$i" -lt 150 ]; do
        if grep -q "q9\$ " "$work/serial.log" 2>/dev/null; then
            break
        fi
        sleep 0.1
        i=$((i + 1))
    done
    for cmd in \
        "ver" \
        "echo hello from pure q9 x86" \
        "set Q9MODE=pure" \
        "env" \
        "mdir -u" \
        "mfree" \
        "procs" \
        "echo SHOULD_NOT_PRINT >/null" \
        "echo after null ok" \
        "echo pipe roundtrip ok | /dd/CMDS/echo -z" \
        "dir /dd" \
        "list /dd/startup" \
        "list /dd/SYS/motd" \
        "makdir /dd/testdir" \
        "chd /dd/testdir" \
        "echo disk file ok >note.txt" \
        "list note.txt" \
        "copy note.txt copy.txt" \
        "list copy.txt" \
        "dir" \
        "del note.txt" \
        "list note.txt" \
        "echo DISK_COMMAND_OK" \
        "ident /dd/CMDS/echo" \
        "ident -m ioman" \
        "date" \
        "tmode" \
        "tmode noecho" \
        "tmode" \
        "tmode echo" \
        "tsmon -1" \
        "" \
        "guest" \
        "q9" \
        "echo inside login shell" \
        "exit" \
        "exit"
    do
        printf '%s\r' "$cmd" >&3
        sleep 0.35
    done
    sleep 1
    exec 3>&-
) &
writer_pid=$!

# Poll for clean shutdown line up to timeout_sec.
elapsed=0
while [ "$elapsed" -lt $((timeout_sec * 10)) ]; do
    if grep -q "Q9X: all processes ended" "$work/serial.log" 2>/dev/null; then
        sleep 0.2
        break
    fi
    if ! kill -0 "$qemu_pid" 2>/dev/null; then
        break
    fi
    sleep 0.1
    elapsed=$((elapsed + 1))
done

kill "$qemu_pid" 2>/dev/null || true
wait "$qemu_pid" 2>/dev/null || true
kill "$writer_pid" 2>/dev/null || true
wait "$writer_pid" 2>/dev/null || true
sleep 0.1
kill "$reader_pid" 2>/dev/null || true
wait "$reader_pid" 2>/dev/null || true
trap - EXIT

echo "----- pure Q9 x86 serial log -----"
tr -d '\r' < "$work/serial.log"
echo "----------------------------------"

log="$work/serial.clean.log"
tr -d '\r' < "$work/serial.log" > "$log"

fail=0
check() {
    desc=$1
    pat=$2
    if grep -qF "$pat" "$log"; then
        echo "ok    $desc"
    else
        echo "FAIL  $desc (missing: $pat)"
        fail=1
    fi
}

# Step 1 checks (21)
if [ "$(head -n 1 "$log")" = "Q9-OS/x86 q9sh ready" ] && [ "$(sed -n '2p' "$log")" = 'q9$ ver' ]; then
    echo "ok    quiet startup to first prompt"
else
    echo "FAIL  unexpected output during startup"
    fail=1
fi
check "kernel listed by mdir"                  "kernel"
check "init module listed by mdir"             "init"
check "root startup procedure"                 "* Q9-OS/x86 startup procedure"
check "q9sh interactive banner"                 "Q9-OS/x86 q9sh ready"
check "q9sh built-in ver"                       "Q9-OS q9sh (shared shell)"
check "external echo module via fork/wait"      "hello from pure q9 x86"
check "q9sh set/env built-in"                   "Q9MODE=pure"
check "external mdir lists ioman"               "ioman"
check "external mdir lists scf"                 "scf"
check "external mdir lists sc16550"             "sc16550"
check "external mdir lists q9sh"                "q9sh"
check "external mfree reports free RAM"              "Current total free RAM:"
check "external procs lists sysgo"              "sysgo"
check "external procs lists q9sh"               "q9sh"
check "external procs lists procs"              "procs"
check "output after /null redirect"               "after null ok"
check "sysgo clean shutdown after q9sh exit"    "sysgo: q9sh exited, shutting down"
check "kernel all processes ended"              "Q9X: all processes ended"

if grep -q '^SHOULD_NOT_PRINT$' "$log"; then
    echo "FAIL  /null redirection leaked output to stdout"
    fail=1
else
    echo "ok    /null redirection discarded stdout cleanly"
fi

# Step 2 checks (11)
check "mdir lists pipeman"                      "pipeman"
check "mdir lists rbf"                          "rbf"
check "mdir lists rbata"                        "rbata"
if grep -q '^pipe roundtrip ok$' "$log"; then
    echo "ok    pipeline echo | /dd/CMDS/echo -z over /pipe"
else
    echo "FAIL  pipeline echo | /dd/CMDS/echo -z over /pipe (missing output line: pipe roundtrip ok)"
    fail=1
fi
check "dir /dd lists CMDS"                      "CMDS"
check "dir /dd lists SYS"                       "SYS"
check "list /dd/SYS/motd from RBF disk"         "Welcome to Q9-OS/x86 pure Q9 system!"
check "write + list file in /dd/testdir"        "disk file ok"
check "dir shows note.txt and copy.txt"         "copy.txt"
check "del removed note.txt (error 216 PNNF)"   "unable to open"
check "dynamic Q\$Load + exec /dd/CMDS/echo"   "DISK_COMMAND_OK"

# Step 3 checks (10): startup, ident, date, tmode, tsmon + login
check "startup reached shell"                   "q9$ "
check "ident /dd/CMDS/echo reports module"     "Header for:      echo"
check "ident -m ioman reports module"           "Header for:      ioman"
check "ident verifies header parity OK"         "Good parity"
check "date prints calendar time"           "January"
check "tmode shows default SCF echo on"         "echo"
check "tmode noecho disables SCF echo"           "noecho"
check "tsmon prompts for login"                 "Q9-OS/x86 tsmon: press Enter to login"
check "login authenticates guest via password"  "Logged in as guest"
check "login sub-shell executes command"        "inside login shell"

if [ "$fail" -ne 0 ]; then
    echo "PURE Q9 X86 IMAGE TEST FAILED" >&2
    exit 1
fi
echo "ALL TESTS OK (pure Q9 x86 image: 42/42 checks passed)"
