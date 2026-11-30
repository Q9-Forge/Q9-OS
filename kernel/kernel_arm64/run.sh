#!/bin/sh
# Normal system boot includes the provisioned disk commands and DriveWire.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
out=${1:-"$here/build"}
mkdir -p "$out"
out=$(CDPATH= cd -- "$out" && pwd)
export Q9A_BUILD_DIR="$out"
exec sh "$here/run_rfm.sh"
