#!/bin/sh
# Host tests for code used by both Q9 module calling conventions.
set -eu
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
check() {
    "${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
        "$@" -o "$out/test"
    "$out/test"
    echo "PASS $1"
}
check ioman/tests/test_paths.c
check manager/scf/tests/stream_test.c
check manager/scf/tests/null_test.c driver/scf/null/q9null.c
check driver/scf/sc16550/tests/uart_test.c
check driver/scf/sc16550/tests/uart_test.c -DTEST_IRQ
check manager/rbf/tests/volume_test.c
check manager/pipe/tests/pipe_common_test.c manager/pipe/pipe_common/pipe.c
check driver/block/ata/tests/pio_test.c
check driver/block/mapped/tests/block_test.c -Iinclude
check driver/block/ahci/tests/test_ahci.c driver/block/ahci/ahci.c -Iinclude
check driver/block/sd/tests/sdhost_test.c driver/block/sd/common/sdhost.c
check driver/block/sd/tests/firmware_test.c
