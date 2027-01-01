#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:        usb_host_test.py
#
# Description: Controller-independent USB tests on the host, with ASan/UBSan: tests/host_test.c
#              (bus core, HID boot keyboard, console binding of driver/usb/host) and
#              tests/xhci_failure_test.c (xHCI allocation failures, DMA widths, deadlines,
#              failed halt). No QEMU needed; tests/usb_xhci_test.py checks against emulated xHCI.
#              Q9A_HOST_CC selects the host compiler (default cc).
# Owner:       bgp / cla
# Version:     0.30
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-01| 0.10| Initial version (branch feature/usb-host)                                | bgp
# 26-12-11| 0.20| Taken over to main without the former scusb driver                       | cla
# 26-12-29| 0.30| Build the German layout record and pass it to host_test.c               | cla
#---------+-----+--------------------------------------------------------------------------+------
from pathlib import Path
import os
import platform
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
repo = root.parents[1]
out = root / 'build/usb-host-test'
out.mkdir(parents=True, exist_ok=True)
cc = os.environ.get('Q9A_HOST_CC', 'cc')
flags = ['-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined', '-g', '-I' + str(repo)]

subprocess.run([cc, *flags, str(root / 'tests/host_test.c'), str(repo / 'driver/usb/host/bus.c'),
                str(repo / 'driver/input/hid.c'), str(repo / 'driver/usb/host/console.c'),
                '-o', str(out / 'check')], check=True)
subprocess.run([sys.executable, str(repo / 'tools/image/common/keymaps.py'), str(out / 'keymaps')],
               check=True, stdout=subprocess.DEVNULL)
subprocess.run([str(out / 'check'), str(out / 'keymaps/de')], check=True)

if platform.machine().lower() in ('x86_64', 'amd64', 'i686'):
    subprocess.run([cc, *flags, '-I' + str(repo / 'kernel/ports/x86'),
                    '-I' + str(repo / 'kernel/core'), str(root / 'tests/uhci_transfer_test.c'),
                    '-o', str(out / 'uhci-transfer')], check=True)
    subprocess.run([str(out / 'uhci-transfer')], check=True)

subprocess.run([cc, *flags, str(root / 'tests/xhci_failure_test.c'), str(repo / 'driver/usb/xhci/xhci.c'),
                '-o', str(out / 'failure')], check=True)
subprocess.run([str(out / 'failure')], check=True)
