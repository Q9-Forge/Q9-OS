#!/bin/sh
# Run RV64 QEMU with the persistent DriveWire-backed /dd filesystem.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
exec sh "$here/run_rfm.sh" "$@"
