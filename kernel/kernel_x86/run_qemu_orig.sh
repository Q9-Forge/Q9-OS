#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         run_qemu_orig.sh
#
# Description:  Boot the test kernel together with existing x86 modules (not part of this
#               repository) to check that they run on this kernel. The test init module is changed
#               in a temporary copy: I/O manager "ioman", the first process and optionally its
#               parameter string.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: sh run_qemu_orig.sh <first-process> <module>...
#   Builds the kernel with Q9X_TRACE (failing services are logged), appends
#   the given existing x86 modules to the boot file and boots it in QEMU.
#   A module without '/' is taken from Q9X_ORIG_DIR (required). All other
#   environment variables (input, disk, network, monitor script, ...) are
#   described in kernel/kernel_x86/README.md. Q9X_WORK is the work
#   directory (default /tmp/q9x86-orig); when the watchdog ends QEMU, the
#   registers and the screen are saved there.

set -u

[ $# -ge 1 ] || { echo "usage: $0 <first-process> <module>..." >&2; exit 2; }
[ -n "${Q9X_ORIG_DIR:-}" ] || { echo "set Q9X_ORIG_DIR" >&2; exit 2; }
first=$1; shift
srcdir=$(cd "$(dirname "$0")" && pwd)
work=${Q9X_WORK:-/tmp/q9x86-orig}
[ -d /opt/homebrew/bin ] && PATH="/opt/homebrew/bin:$PATH"

rm -rf "$work"; mkdir -p "$work/src"
cp -R "$srcdir/." "$work/src/"
rm -rf "$work/src/build"
init="$work/src/tests/modules/init.S"

# Step 1: I/O manager, first process and parameters in the init module.
sed -e 's|^    .long 0  *\/\* 0x30 I/O manager \*\/|    .long str_ioman - mod_start /* 0x30 */|' \
    -e "s|^    .asciz \"sysgo\"|    .asciz \"$first\"|" "$init" > "$init.new"
if [ -n "${Q9X_PARAMS:-}" ]; then
    sed -e "s|^    .asciz \"q9 test\"|    .asciz \"$Q9X_PARAMS\"|" "$init.new" > "$init"
else
    cp "$init.new" "$init"
fi
awk '/^mod_end:/ { print "str_ioman:"; print "    .asciz \"ioman\"" } { print }' \
    "$init" > "$init.new" && mv "$init.new" "$init"

# Step 2: build with tracing, append the existing x86 modules.
Q9X_TRACE=1 Q9X_TRACE_PROC=${Q9X_TRACE_PROC:-} Q9X_VARIANT=test \
    sh "$work/src/build.sh" "$work/build" \
    > "$work/build.log" 2>&1 || { tail -20 "$work/build.log"; exit 1; }
if [ "${Q9X_BOOT:-}" = orig ]; then
    # Only existing x86 modules, the external init among them: the system
    # starts the way the init module says (first process, devices).
    : > "$work/bootfile"
else
    cp "$work/build/bootfile" "$work/bootfile"
fi
for module in "$@"; do
    case "$module" in
        */*) file=$module ;;                # path given: use it as is
        *)   file=$Q9X_ORIG_DIR/$module ;;
    esac
    if [ "$module" = init ] &&
       [ -n "${Q9X_CONSOLE:-}${Q9X_INIT_PARAMS:-}" ]; then
        # Work copy only: the console name "/term" of the external init
        # becomes Q9X_CONSOLE (at most 5 characters), the parameter line
        # of the first process (the string that starts with "setenv")
        # becomes Q9X_INIT_PARAMS (not longer); both padded with NUL.
        Q9X_CONSOLE=${Q9X_CONSOLE:-/term} perl -0777 -pe '
            my $c = $ENV{Q9X_CONSOLE}; $c .= "\0" x (5 - length $c);
            s{/term\0}{$c\0};
            if (defined $ENV{Q9X_INIT_PARAMS} && $ENV{Q9X_INIT_PARAMS} ne "") {
                s{(setenv[^\0]*)\0}{
                    my $p = $ENV{Q9X_INIT_PARAMS};
                    die "Q9X_INIT_PARAMS too long\n" if length $p > length $1;
                    $p . ("\0" x (length($1) - length($p))) . "\0"
                }e;
            }' "$file" > "$work/init.patched" || exit 1
        file=$work/init.patched
    fi
    cat "$file" >> "$work/bootfile" || exit 1
done

# Step 3: boot and show the log. With Q9X_INPUT the serial line is a
# pair of named pipes: the output is copied to the log, the input text
# (printf escapes allowed) is sent after Q9X_INPUT_DELAY seconds.
serial="file:$work/serial.log"
if [ -n "${Q9X_INPUT_FILE:-}" ]; then
    Q9X_INPUT=${Q9X_INPUT:-%s}          # sent as is, after Q9X_INPUT
fi
if [ -n "${Q9X_INPUT:-}" ]; then
    mkfifo "$work/com1.in" "$work/com1.out"
    serial="pipe:$work/com1"
    cat "$work/com1.out" > "$work/serial.log" &
    reader_pid=$!
fi
nic=""
if [ -n "${Q9X_NIC:-}" ]; then
    # Network card on QEMU's user-mode network (no host setup needed).
    # Q9X_HOSTFWD forwards host ports into the system (comma-separated
    # host:guest pairs, TCP, bound to the local host only). QEMU would
    # forward to 10.0.2.15; the system's own address must be named.
    fwd=""
    guest=${Q9X_GUEST_ADDR:-10.0.2.14}
    for pair in $(printf '%s' "${Q9X_HOSTFWD:-}" | tr ',' ' '); do
        fwd="$fwd,hostfwd=tcp:127.0.0.1:${pair%%:*}-$guest:${pair##*:}"
    done
    nic="-netdev user,id=net0$fwd -device $Q9X_NIC,netdev=net0"
fi
debug=""
if [ -n "${Q9X_QEMU_DEBUG:-}" ]; then
    # QEMU's own log (e.g. "int,cpu_reset": exceptions and resets with
    # the CPU state), to find the cause of a sudden reset.
    debug="-d $Q9X_QEMU_DEBUG -D $work/qemu.log"
fi
disk=""
if [ -n "${Q9X_DISK:-}" ]; then
    # Never written: QEMU keeps all changes in a temporary overlay. The
    # link avoids blanks and commas of the real path on the command line.
    ln -s "$Q9X_DISK" "$work/disk.img" || exit 1
    disk="-drive file=$work/disk.img,format=raw,if=ide,index=0,snapshot=on"
fi
# The monitor socket lets the watchdog save the registers of a hang.
monitor="unix:$work/monitor.sock,server,nowait"
# shellcheck disable=SC2086
qemu-system-i386 -machine pc -cpu qemu32 -m "${Q9X_QEMU_MEM:-64}" \
    -kernel "$work/build/q9kernel.elf" -initrd "$work/bootfile" \
    -display none -monitor "$monitor" -serial "$serial" -no-reboot $disk $nic $debug \
    -device isa-debug-exit,iobase=0xf4,iosize=0x04 &
qemu_pid=$!
if [ -n "${Q9X_INPUT:-}" ]; then
    ( sleep "${Q9X_INPUT_DELAY:-3}"
      exec 3> "$work/com1.in"
      printf "$Q9X_INPUT" "" >&3
      if [ -n "${Q9X_INPUT_FILE:-}" ]; then
          # One line at a time with a pause: the driver's input buffer
          # is small, and nothing slows the virtual line down.
          cr=$(printf '\r')
          while IFS= read -r line || [ -n "$line" ]; do
              line=${line%"$cr"}          # CRLF files: one CR only
              printf '%s\r' "$line" >&3
              sleep "${Q9X_INPUT_PACE:-0.05}"
          done < "$Q9X_INPUT_FILE"
      fi
      exec 3>&- ) &
fi
if [ -n "${Q9X_KEYS:-}" ]; then
    # Keyboard input for a VGA console: every character of Q9X_KEYS is
    # typed through the monitor (\r = Enter, \033 = Escape).
    ( sleep "${Q9X_INPUT_DELAY:-3}"
      printf "$Q9X_KEYS" | od -An -tx1 -v | tr -s ' \n' '\n\n' |
      while read -r hex; do
          [ -n "$hex" ] || continue
          case $hex in
              0d) key=ret ;;   1b) key=esc ;;   20) key=spc ;;
              2f) key=slash ;; 2d) key=minus ;; 2e) key=dot ;;
              3d) key=equal ;; 2c) key=comma ;; 3b) key=semicolon ;;
              5f) key=shift-minus ;; 3e) key=shift-dot ;; 3c) key=shift-comma ;;
              *)  c=$(printf "\\$(printf %o 0x$hex)")
                  case $c in
                      [A-Z]) key=shift-$(printf %s "$c" | tr A-Z a-z) ;;
                      *)     key=$c ;;
                  esac ;;
          esac
          printf 'sendkey %s\n' "$key" | nc -U "$work/monitor.sock" -w 1 \
              >/dev/null 2>&1
          sleep "${Q9X_INPUT_PACE:-0.05}"
      done ) &
fi
if [ -n "${Q9X_MONITOR_SCRIPT:-}" ]; then
    # Timed QEMU monitor commands: a line "wait N" sleeps N seconds, any
    # other line goes to the monitor (sendkey, mouse_move, mouse_button,
    # screendump ...). "$work" in a line stands for the work directory.
    ( while IFS= read -r line || [ -n "$line" ]; do
          case $line in
              ''|'#'*) ;;
              'wait '*) sleep "${line#wait }" ;;
              *) printf '%s\n' "$line" | sed "s|\$work|$work|g" |
                     nc -U "$work/monitor.sock" -w 1 >/dev/null 2>&1 ;;
          esac
      done < "$Q9X_MONITOR_SCRIPT" ) &
fi
( sleep "${Q9X_QEMU_TIMEOUT:-20}"
  # The screen of a VGA console (text mode) is saved as well.
  printf 'screendump %s\n' "$work/screen.ppm" |
      nc -U "$work/monitor.sock" -w 2 >/dev/null 2>&1
  for sample in 1 2 3 4 5; do
      printf 'info registers\nx/24wx $esp\n' |
          nc -U "$work/monitor.sock" -w 1 >> "$work/registers.txt" 2>/dev/null
  done
  kill "$qemu_pid" 2>/dev/null ) >/dev/null 2>&1 &
watchdog_pid=$!
status=0
wait "$qemu_pid" || status=$?
kill "$watchdog_pid" 2>/dev/null || true
wait "$watchdog_pid" 2>/dev/null || true
if [ -n "${Q9X_INPUT:-}" ]; then
    # QEMU may have ended without ever opening the pipes (bad option):
    # then reader and writer would wait forever. The reader gets a moment
    # to copy what is left in the pipe.
    sleep 1
    kill "$reader_pid" 2>/dev/null || true
    wait "$reader_pid" 2>/dev/null
    pkill -P $$ 2>/dev/null || true
fi
cat "$work/serial.log"
echo "QEMU exit status $status (33 = all processes ended)"
