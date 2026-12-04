#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
q9os=$(CDPATH= cd -- "$here/../../../.." && pwd)
flux=${Q9_FLUX_ROOT:-"$q9os/../Q9-Flux"}
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT HUP INT TERM
${CC:-cc} -std=c99 -D_DEFAULT_SOURCE -I"$here/.." \
    -I"$flux/Q9-Flux-68k/src/devices/dhf" \
    "$here/transfer_test.c" "$here/../dhf_transfer.c" \
    "$flux/Q9-Flux-68k/src/devices/dhf/dhf_emu_device.c" \
    "$flux/Q9-Flux-Devices/DHF/src/dhf_host_fs.c" \
    "$flux/Q9-Flux-68k/src/devices/dhf/dhf_socket_client.c" \
    -o "$temp/transfer-test"
"$temp/transfer-test"
