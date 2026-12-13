#!/bin/sh
# Own a local DriveWire server and a dedicated QEMU virtio console connection.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
server=${Q9A_DRIVEWIRE_SERVER:-"$here/../../../../DriveWire/swift/.build/release/drivewire-server"}
port=${Q9A_DRIVEWIRE_PORT:-65504}
out=${Q9A_BUILD_DIR:-"$here/build"}
share=${1:-"$out/rfm-share"}
if [ ! -x "$server" ]; then
    echo "Build DriveWire/swift with swift build -c release, or set Q9A_DRIVEWIRE_SERVER." >&2
    exit 1
fi
mkdir -p "$share/DD"
if [ "$#" -eq 0 ]; then
    if [ ! -f "$share/DD/hello.txt" ]; then
        printf 'Hello from the Mac through DriveWire RFM!\r\n' > "$share/DD/hello.txt"
    fi
fi
share=$(CDPATH= cd -- "$share" && pwd)
PATH="/opt/homebrew/bin:$PATH"
sh "$here/build.sh" "$out"
out=$(CDPATH= cd -- "$out" && pwd)
python3 "$here/system_image.py" "$out" "$share"
. "$here/../../../tools/image/common/drivewire.sh"
start_drivewire
echo "DriveWire RFM root: $share (TCP $port). Try: dir /dd"
echo "Exit QEMU with Ctrl-A followed by X; the owned DriveWire server will stop."
qemu-system-aarch64 -machine virt,gic-version=2 -accel tcg -cpu cortex-a72 \
    -smp 1 -m 128M -kernel "$out/q9boot.elf" -nographic \
    -global virtio-mmio.force-legacy=false -device virtio-serial-device \
    -chardev "socket,id=dw,host=127.0.0.1,port=$port" -device virtconsole,chardev=dw
