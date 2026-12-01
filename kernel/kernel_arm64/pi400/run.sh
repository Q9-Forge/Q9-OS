#!/bin/sh
# Run Q9's virt target on a Pi 400 Linux host using KVM (not standalone boot).
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
image=${1:-"$here/q9boot.elf"}
host=${Q9A_DRIVEWIRE_HOST:-127.0.0.1}
port=${Q9A_DRIVEWIRE_PORT:-65506}
accel=${Q9A_ACCEL:-kvm}
case "$accel" in
    kvm)
        if [ ! -r /dev/kvm ] || [ ! -w /dev/kvm ]; then
            echo "Q9 requires read/write access to /dev/kvm; set Q9A_ACCEL=tcg for software emulation." >&2
            exit 1
        fi
        cpu=host ;;
    tcg) cpu=cortex-a72 ;;
    *) echo "Q9A_ACCEL must be kvm or tcg." >&2; exit 2 ;;
esac
if [ ! -f "$image" ]; then echo "Q9 boot image not found: $image" >&2; exit 1; fi
printf 'Q9 on Linux/%s; DriveWire %s:%s. Exit: Ctrl-A, X.\n' "$accel" "$host" "$port"
exec qemu-system-aarch64 -machine virt,gic-version=2 -accel "$accel" -cpu "$cpu" \
    -smp 1 -m 128M -kernel "$image" -nographic -nic none \
    -global virtio-mmio.force-legacy=false -device virtio-serial-device \
    -chardev "socket,id=dw,host=$host,port=$port,nodelay=on" -device virtconsole,chardev=dw
