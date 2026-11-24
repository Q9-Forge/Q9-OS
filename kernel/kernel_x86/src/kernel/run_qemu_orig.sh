#!/bin/sh
#
# File:        run_qemu_orig.sh
# Description: Boot the test kernel together with existing x86
#              modules (not part of this repository) to check that they
#              run on this kernel. The test init module is changed in a
#              temporary copy: I/O manager "ioman", the first process and
#              optionally its parameter string.
# Owner:       afoe
# Version:     0.1.0
# Date:        2026-11-15
#
# Edition history:
#   Ed.  Date        Who   Description
#   1    2026-11-15  fbl   Initial version.
#   2    2026-11-15  fbl   Serial input (Q9X_INPUT, Q9X_INPUT_DELAY);
#                          modules may be given with a path; RAM size
#                          (Q9X_QEMU_MEM); input from a file
#                          (Q9X_INPUT_FILE); disk image (Q9X_DISK);
#                          external boot (Q9X_BOOT=orig).
#   3    2026-11-15  fbl   PC keyboard input (Q9X_KEYS); the watchdog
#                          saves the VGA screen.
#   4    2026-11-16  fbl   Network card (Q9X_NIC); port forwarding
#                          (Q9X_HOSTFWD).
#   5    2026-11-17  fbl   QEMU debug log (Q9X_QEMU_DEBUG); timed monitor
#                          commands (Q9X_MONITOR_SCRIPT).
#
# Usage: sh run_qemu_orig.sh <first-process> <module>...
#   A module without '/' is taken from Q9X_ORIG_DIR.
# Environment:
#   Q9X_ORIG_DIR      directory holding the existing x86 modules (required)
#   Q9X_PARAMS        parameter string of the first process (optional)
#   Q9X_INPUT         text sent to COM1, printf escapes allowed (optional)
#   Q9X_INPUT_FILE    text file sent after Q9X_INPUT, line by line with
#                     CR line ends and Q9X_INPUT_PACE seconds (default
#                     0.05) between the lines (optional)
#   Q9X_INPUT_DELAY   seconds before the input is sent (default 3)
#   Q9X_QEMU_TIMEOUT  watchdog in seconds (default 20)
#   Q9X_QEMU_MEM      RAM in MiB (default 64; the RAM disk r0 takes 16)
#   Q9X_DISK          raw disk image attached as the first IDE disk; it
#                     is never changed (snapshot mode)
#   Q9X_BOOT=orig     boot file of the given existing x86 modules only (no
#                     test modules; the external init is one of them;
#                     <first-process> is then ignored)
#   Q9X_CONSOLE       console device for an external init module, e.g.
#                     /t1 instead of /term (changed in the work copy)
#   Q9X_INIT_PARAMS   parameter line of the first process for an external
#                     init module (not longer than its own)
#   Q9X_KEYS          text typed on the PC keyboard (QEMU monitor sendkey),
#                     printf escapes allowed; for a VGA/keyboard console
#   Q9X_NIC           QEMU network card on the user-mode network, e.g.
#                     ne2k_isa,iobase=0x340,irq=9 (as descriptor spne0)
#   Q9X_HOSTFWD       with Q9X_NIC: TCP ports of the local host forwarded
#                     into the system, e.g. 2323:23,2121:21
#   Q9X_MONITOR_SCRIPT  file with timed QEMU monitor commands: "wait N"
#                     sleeps N seconds, other lines are sent to the monitor
#                     (sendkey, mouse_move dx dy, mouse_button 1,
#                     screendump $work/name.ppm); for a graphical system
#   Q9X_QEMU_DEBUG    QEMU log items (-d), written to $Q9X_WORK/qemu.log,
#                     e.g. int,cpu_reset to find the cause of a reset
#   Q9X_GUEST_ADDR    IP address of the system for Q9X_HOSTFWD (default
#                     10.0.2.14, as the external test disk configures enet0)
# When the watchdog ends QEMU, the CPU registers at that moment are saved
# in $Q9X_WORK/registers.txt (QEMU monitor), to locate a hang, and the
# VGA screen in $Q9X_WORK/screen.ppm.
#   Q9X_WORK          work directory (default /tmp/q9x86-orig)
#
# Example (external echo through IOMan, SCF and the 16550 driver):
#   Q9X_ORIG_DIR=/path/to/modules Q9X_PARAMS='echo hello\n' \
#       sh run_qemu_orig.sh q9io ioman scf sc16550 t1 picsub echo csl
# The kernel is built with Q9X_TRACE, so failing services are logged.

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
init="$work/src/modules/init.S"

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
