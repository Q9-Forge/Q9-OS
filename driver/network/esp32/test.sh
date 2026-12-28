#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -f "$tmp/resident" "$tmp/test" "$tmp/esp_start.o" "$tmp/esp_idf.o" "$tmp/radio.o"; rmdir "$tmp"' EXIT
cc -std=c11 -Wall -Werror -fsanitize=address,undefined -I../../../include -I. -Itests \
    station.c esp_idf.c esp_start.c tests/radio.c -o "$tmp/test"
"$tmp/test"
echo "PASS station bridge with mock SDK"
(
    cd ../../..
    cc -std=c11 -Wall -Werror -fsanitize=address,undefined -Iinclude -Ikernel/core \
        -DQ9X_HOSTED -DQ9_TCP_SLOTS=1 -DQ9_UDP_SLOTS=1 -DQ9_DNS_CACHE=2 -DQ9_TCP_LINGER=32 \
        manager/network/tests/resident_test.c manager/network/common/module.c \
        manager/network/common/service.c manager/network/common/tcp.c \
        manager/network/common/dns.c manager/network/common/route.c -o "$tmp/resident"
    "$tmp/resident"
)
if [ -n "${ESP32_SDK:-}" ]; then
    for name in esp_idf esp_start; do
        "$Q9E_CC" -Wall -Werror -DESP_PLATFORM -I../../../include \
            -I"$ESP32_SDK/qio_qspi/include" -iprefix "$ESP32_SDK/include/" \
            @"$ESP32_SDK/flags/includes" -c "$name.c" -o "$tmp/$name.o"
    done
    "$Q9E_CC" -nostdlib -r "$tmp/esp_start.o" "$tmp/esp_idf.o" -L"$ESP32_SDK/lib" \
        -Wl,--start-group -lesp_wifi -lnet80211 -lpp -lesp_phy -Wl,--end-group -o "$tmp/radio.o"
    echo "PASS Espressif compile and partial link (runtime still required)"
fi
