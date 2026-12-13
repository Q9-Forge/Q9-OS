#!/bin/sh
# Host tests for code used by both Q9 module calling conventions.
set -eu
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
check() {
    "${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \
        "$@" -o "$out/test"
    "$out/test"
    echo "PASS $1"
}
check ioman/tests/test_paths.c
check manager/scf/tests/stream_test.c
check manager/rbf/tests/volume_test.c
check manager/pipe/tests/pipe_common_test.c manager/pipe/pipe_common/pipe.c
check driver/rbf/ata/tests/pio_test.c
check driver/block/ahci/test_ahci.c driver/block/ahci/ahci.c -Iinclude
