#!/bin/sh
# Own the local DriveWire server and attach its persistent host directory to QEMU.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
out=${1:-"$here/build"}
share=${2:-"$out/rfm-share"}
server=${Q9R_DRIVEWIRE_SERVER:-"$here/../../../../q9-host-bin/drivewire-server"}
port=${Q9R_DRIVEWIRE_PORT:-65505}
qemu=${Q9R_QEMU:-qemu-system-riscv64}
if [ ! -x "$server" ]; then
    echo "Set Q9R_DRIVEWIRE_SERVER to the DriveWire server executable." >&2
    exit 1
fi
mkdir -p "$share/DD"
share=$(CDPATH= cd -- "$share" && pwd)
sh "$here/build.sh" "$out"
out=$(CDPATH= cd -- "$out" && pwd)
python3 "$here/system_image.py" "$out" "$share"
if [ ! -f "$share/DD/hello.txt" ]; then
    printf 'Persistent RV64 Q9 storage is working.\r\n' > "$share/DD/hello.txt"
fi
. "$here/../../../tools/image/common/drivewire.sh"
start_drivewire
echo "Q9 RV64 /dd is stored in $share/DD (DriveWire TCP $port)."
echo "Files remain there after QEMU exits. Exit QEMU with Ctrl-A, then X."
"$qemu" -machine virt -cpu rv64 -m 128M -bios none \
    -kernel "$out/q9riscv64.elf" -nographic \
    -global virtio-mmio.force-legacy=false -device virtio-serial-device \
    -chardev "socket,id=dw,host=127.0.0.1,port=$port" -device virtconsole,chardev=dw
