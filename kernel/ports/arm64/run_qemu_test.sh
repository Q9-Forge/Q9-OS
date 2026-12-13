#!/bin/sh
# Boot on QEMU's emulated ARM64 virt machine; bounded test, no disk image.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
out=${1:-"$here/build/test"}
mkdir -p "$out"
out=$(CDPATH= cd -- "$out" && pwd)
PATH="/opt/homebrew/bin:$PATH"
Q9A_VARIANT=test sh "$here/build.sh" "$out"
python3 - "$out" "${Q9A_QEMU_TIMEOUT:-15}" <<'PY'
from pathlib import Path
import subprocess, sys
out = Path(sys.argv[1])
command = ['qemu-system-aarch64', '-machine', 'virt,gic-version=2', '-accel', 'tcg',
           '-cpu', 'cortex-a72', '-smp', '1', '-m', '128M',
           '-kernel', str(out / 'q9boot.elf'), '-display', 'none',
           '-monitor', 'none', '-serial', 'stdio', '-no-reboot',
           '-semihosting-config', 'enable=on,target=native']
try:
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            timeout=float(sys.argv[2]))
except subprocess.TimeoutExpired as error:
    (out / 'serial.log').write_bytes(error.stdout or b'')
    raise SystemExit('ARM64 bootstrap timed out; see build/serial.log')
(out / 'serial.log').write_bytes(result.stdout)
sys.stdout.buffer.write(result.stdout)
if result.returncode or b'Q9 ARM64: BOOTSTRAP PASS' not in result.stdout:
    raise SystemExit('ARM64 bootstrap failed')
print('ARM64 QEMU bootstrap test passed.')
PY
