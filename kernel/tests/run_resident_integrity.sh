#!/usr/bin/env bash
set -euo pipefail
repo=$(cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$repo"
port=${1:?Specify x86, x86-64, arm32, arm64, rv64 or esp32}
out="$repo/build/ci-crc/$port"
mkdir -p "$out"

case "$port" in
    x86)
        Q9X_VARIANT=release Q9X_SYSGO_PARAMS=once sh tools/image/x86/mk_x86_image.sh "$out"
        python3 kernel/ports/x86/tests/test_integrity.py "$out"
        ;;
    x86-64)
        Q9_X64_DISK=1 sh kernel/ports/x86_64/build.sh "$out"
        sh kernel/ports/x86_64/uefi/build.sh "$out"
        firmware=${Q9_CRC_UEFI_FIRMWARE:-"$out/firmware"}
        if [[ -z "${Q9_CRC_UEFI_FIRMWARE:-}" ]]; then
            mkdir -p "$firmware"
            ln -sfn /usr/share/OVMF/OVMF_CODE_4M.fd "$firmware/edk2-x86_64-code.fd"
            ln -sfn /usr/share/OVMF/OVMF_VARS_4M.fd "$firmware/edk2-i386-vars.fd"
        fi
        PYTHONPATH="$repo/tools/image/x86:$repo/tools/image/common" \
            python3 kernel/ports/x86_64/test_uefi.py "$out" "$firmware" --integrity-only
        ;;
    arm32)
        Q9_ARM32_OUT="$out" sh kernel/ports/arm32/build.sh
        python3 kernel/ports/arm32/test_integrity.py "$out"
        ;;
    arm64)
        python3 kernel/ports/arm64/tests/signal_test.py
        ;;
    rv64)
        python3 kernel/ports/riscv64/test_integrity.py "$out"
        ;;
    esp32)
        "${Q9E_PYTHON:-python3}" kernel/ports/esp32/build_all.py
        "${Q9E_PYTHON:-python3}" kernel/ports/esp32/tests/system_test.py --integrity-only
        ;;
    *)
        echo "Unknown QEMU port $port" >&2
        exit 2
        ;;
esac
