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
check manager/scf/tests/line_test.c -Iinclude
check manager/scf/tests/utf8_test.c -Iinclude
check manager/scf/tests/mapping_test.c
check manager/scf/tests/flow_test.c
check manager/scf/tests/signal_ahead_test.c
check manager/scf/tests/null_test.c driver/scf/null/q9null.c
check driver/scf/sc16550/tests/uart_test.c
check driver/scf/sc16550/tests/uart_test.c -DTEST_IRQ
check driver/scf/bcmrng/test.c -Iinclude
check driver/network/genet/test.c driver/network/genet/probe.c
check manager/rbf/tests/volume_test.c
check manager/pipe/tests/pipe_common_test.c manager/pipe/pipe_common/pipe.c
check driver/block/ata/tests/pio_test.c
check driver/block/mapped/tests/block_test.c -Iinclude
check driver/block/ahci/tests/test_ahci.c driver/block/ahci/ahci.c -Iinclude
check driver/block/sd/tests/sdhost_test.c driver/block/sd/common/sdhost.c
check driver/block/sd/tests/firmware_test.c
check manager/network/tests/http_test.c
check manager/network/tests/sntp_test.c -Iinclude
check manager/network/tests/terminal_test.c -Iinclude
check manager/network/tests/publish_test.c
if [ -n "${Q9_TEST_ZERO_BOOT:-}" ]; then
    check manager/network/tests/boot_layout_test.c -Iinclude -Ilib/q9rt -Ikernel/paramblock \
        -Ikernel/core -Imanager/network/paramblock -DQ9X_MODULE_SYNC=0x4132 -Wno-unused-function < "$Q9_TEST_ZERO_BOOT"
fi
check manager/network/tests/route_test.c manager/network/common/route.c -Iinclude
check manager/network/tests/service_test.c manager/network/common/route.c manager/network/common/tcp.c -Iinclude
check manager/network/tests/udp_test.c manager/network/common/route.c manager/network/common/tcp.c -Iinclude
check manager/network/tests/tcp_test.c manager/network/common/route.c manager/network/common/tcp.c -Iinclude
if command -v pkg-config >/dev/null && pkg-config --atleast-version=4.9 slirp; then
    check manager/network/tests/loopback_test.c manager/network/common/service.c \
        manager/network/common/route.c manager/network/common/tcp.c -Iinclude -pthread $(pkg-config --cflags --libs slirp)
fi
check manager/network/tests/dns_test.c manager/network/common/service.c manager/network/common/route.c manager/network/common/tcp.c manager/network/common/dns.c -Iinclude
if [ -n "${Q9_TEST_ZERO_PACKET:-}" ]; then
    check manager/network/tests/image_test.c manager/network/common/route.c manager/network/common/tcp.c -Iinclude < "$Q9_TEST_ZERO_PACKET"
fi
check driver/block/sd/tests/bcm_sdhost_test.c driver/block/sd/bcm/sdhost.c
check driver/sdio/tests/discover_test.c driver/sdio/common/discover.c driver/network/brcm/chip.c
check driver/sdio/tests/transfer_test.c driver/sdio/common/discover.c
check driver/network/brcm/tests/firmware_test.c driver/network/brcm/firmware.c driver/network/brcm/scan.c -Iinclude
check driver/network/brcm/tests/scan_test.c driver/network/brcm/scan.c -Iinclude
check driver/network/brcm/tests/private_line_test.c -Iinclude
if [ -n "${Q9_WOLFSSL:-}" ]; then
    # Keep the same pinned sources as the target build, including paths with spaces.
    PYTHONPATH=tools python3 - "$Q9_WOLFSSL" "$out" <<'PY'
import os, subprocess, sys
from q9build.wolf import wpa_sources
wolf, out = sys.argv[1:]
wpa = 'manager/network/wpa2'
subprocess.run([os.getenv('CC','cc'), '-std=c11', '-O1', '-fsanitize=address,undefined',
                '-fno-sanitize-recover=all', '-DWOLFSSL_USER_SETTINGS', '-Iinclude',
                '-I'+wpa, '-I'+wolf, wpa+'/supplicant.c', wpa+'/test.c',
                *wpa_sources(wolf), '-o', out+'/test'], check=True)
PY
    "$out/test"
    PYTHONPATH=tools python3 - "$Q9_WOLFSSL" "$out" <<'PY'
import os, subprocess, sys
from q9build.wolf import wpa_sources
wolf, out = sys.argv[1:]
wpa = 'manager/network/wpa2'
brcm = 'driver/network/brcm'
subprocess.run([os.getenv('CC','cc'), '-std=c11', '-O1', '-fsanitize=address,undefined',
                '-fno-sanitize-recover=all', '-DQ9_HOST_WPA', '-DWOLFSSL_USER_SETTINGS',
                '-Iinclude', '-I'+wpa, '-I'+wolf, 'driver/network/pi400/tests/reconnect_test.c',
                brcm+'/firmware.c', brcm+'/scan.c', wpa+'/supplicant.c',
                *wpa_sources(wolf), '-o', out+'/test'], check=True)
PY
    "$out/test"
fi
check manager/network/tests/native_test.c manager/network/native/path.c manager/network/common/module.c \
    manager/network/common/service.c manager/network/common/route.c manager/network/common/tcp.c \
    manager/network/common/dns.c -Iinclude -Ikernel/core -DQ9X_HOSTED
check manager/network/tests/query_wait_test.c -Iinclude -Ilib/q9rt -Ikernel/native
check manager/network/tests/profile_command_test.c -Iinclude -Ilib/q9rt -Ikernel/native
check manager/network/tests/ping_scan_test.c -Iinclude -Ilib/q9rt -Ikernel/native
check manager/pkman/tests/native_test.c -Iinclude
