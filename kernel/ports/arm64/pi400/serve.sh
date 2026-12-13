#!/bin/sh
# Serve the managed Q9 commands to a separate Linux/Pi host.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
server=${Q9A_DRIVEWIRE_SERVER:-"$here/../../../../../DriveWire/swift/.build/release/drivewire-server"}
share=${1:-"$here/../build/rfm-share"}
bind=${Q9A_DRIVEWIRE_BIND:-127.0.0.1}
port=${Q9A_DRIVEWIRE_PORT:-65506}
if [ ! -x "$server" ]; then echo "Build DriveWire or set Q9A_DRIVEWIRE_SERVER." >&2; exit 1; fi
if [ ! -d "$share/DD/CMDS" ]; then echo "Provision the command share with system_image.py first." >&2; exit 1; fi
exec "$server" --bind "$bind" --tcp-port "$port" --rfm-root "$share"
