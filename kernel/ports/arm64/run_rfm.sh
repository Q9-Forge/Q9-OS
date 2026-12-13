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
"$server" --tcp-port "$port" --rfm-root "$share" > "$out/drivewire.log" 2>&1 &
server_pid=$!
trap 'kill "$server_pid" 2>/dev/null || true; wait "$server_pid" 2>/dev/null || true' EXIT
trap 'exit 130' INT TERM
# Verify the child owns a live listener; a failed bind must not attach to another server.
# The server needs from 0.1 s to about 1 s until it listens (longer on its first start on
# macOS), so wait for the listening port, at most 10 s, instead of a fixed second.
tries=0
while :; do
    if ! kill -0 "$server_pid" 2>/dev/null; then
        cat "$out/drivewire.log" >&2
        exit 1
    fi
    if command -v lsof >/dev/null 2>&1; then
        lsof -nP -a -p "$server_pid" -iTCP:"$port" -sTCP:LISTEN >/dev/null 2>&1 && break
    elif [ "$tries" -ge 5 ]; then
        break
    fi
    tries=$((tries + 1))
    if [ "$tries" -ge 50 ]; then
        echo "DriveWire server does not listen on TCP $port" >&2
        cat "$out/drivewire.log" >&2
        exit 1
    fi
    sleep 0.2
done
echo "DriveWire RFM root: $share (TCP $port). Try: dir /dd"
echo "Exit QEMU with Ctrl-A followed by X; the owned DriveWire server will stop."
qemu-system-aarch64 -machine virt,gic-version=2 -accel tcg -cpu cortex-a72 \
    -smp 1 -m 128M -kernel "$out/q9boot.elf" -nographic \
    -global virtio-mmio.force-legacy=false -device virtio-serial-device \
    -chardev "socket,id=dw,host=127.0.0.1,port=$port" -device virtconsole,chardev=dw
