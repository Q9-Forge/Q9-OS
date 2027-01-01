#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         mk_rbf_disk.py
#
# Description:  Generates a standard Q9 RBF disk image (512-byte sectors) with LSN 0
#               identification sector, allocation bitmap, root directory and arbitrary nested
#               directories/files. Pure Python, zero third-party/reference binaries.
# Owner:        gud / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
# 26-12-07| 0.11| Populate /dd/SYS/startup and /dd/SYS/password (step 3)                   | gud
#---------+-----+--------------------------------------------------------------------------+------

import argparse
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'common'))
from cursors import cursor_files
from distribution import PC_FILES, PC_STARTUP
from procedures import SERIAL_SHELL, startup
from rbf_image import RbfImage, SEC_SIZE


def main() -> int:
    ap = argparse.ArgumentParser(description="Create a pure Q9 RBF disk image.")
    ap.add_argument("-o", "--output", required=True, help="Output raw disk image path")
    ap.add_argument("--sectors", type=int, default=4096, help="Total 512-byte sectors (default 4096 = 2 MiB)")
    ap.add_argument("--volume", default="Q9X86", help="Volume name")
    ap.add_argument("--cmd", action="append", default=[], help="Add module file into /dd/CMDS (host_path[:dest_name])")
    ap.add_argument("--compact", action="store_true", help="Pack large command sets without serial-update padding")
    ap.add_argument("--usb-layout", action="store_true", help="Keep file data aligned to serial update blocks")
    ap.add_argument("--console-font", help="WINMAN GP font records for the local console")
    ap.add_argument("--serial-shell", action="store_true", help="Start a second shell on /t0")
    ap.add_argument("--q9boot", help="Store the kernel-first module stream as /dd/q9boot")
    args = ap.parse_args()

    # The USB installer compares 16 KiB blocks at the same offset. Keep
    # directory metadata together and isolate each command from growth in
    # its neighbors. Only occupied sectors are marked in the RBF bitmap.
    block = 16384 // SEC_SIZE
    rbf = RbfImage(args.sectors, args.volume)
    def location(first, limit, size):
        if not args.usb_layout or args.compact:
            return None
        if size > (limit - first) * block * SEC_SIZE:
            raise ValueError(f'file exceeds USB layout blocks [{first}, {limit})')
        return first * block

    cmds_fd = rbf.mkdir(rbf.root_fd, "CMDS")
    sys_fd = rbf.mkdir(rbf.root_fd, "SYS")

    if args.console_font:
        fonts = rbf.mkdir(sys_fd, "FONTS")
        with open(args.console_font, "rb") as stream:
            data = stream.read()
            rbf.add_file(fonts, "console.fnt", data, data_lsn=location(4, 12, len(data)))
        if args.usb_layout:
            cursors = rbf.mkdir(sys_fd, "CURSORS")
            for name, content in cursor_files().items():
                rbf.add_file(cursors, name, content)
    rbf.add_file(sys_fd, "motd", PC_FILES["SYS/motd"])
    rbf.add_file(
        rbf.root_fd,
        "startup",
        startup(font=bool(args.console_font), cursors=bool(args.console_font and args.usb_layout),
                serial=SERIAL_SHELL if args.serial_shell else '', before=b"* Q9-OS/x86 startup procedure\r",
                after=PC_STARTUP),
    )
    rbf.add_file(
        sys_fd,
        "password",
        b"# user,pass,grp.usr,prio,execdir,datadir,shell\r"
        b"root,,0.0,128,/dd/CMDS,/dd,q9sh\r"
        b"guest,q9,0.10,128,/dd/CMDS,/dd,q9sh\r",
    )
    command_base = 32
    if args.q9boot:
        with open(args.q9boot, "rb") as f:
            data = f.read()
            if args.usb_layout:
                unit = block * SEC_SIZE
                command_base = max(command_base, 12 + (len(data) + unit - 1) // unit)
            rbf.add_file(rbf.root_fd, "q9boot", data, data_lsn=location(12, command_base, len(data)))

    # One 16 KiB block per command, with a separate pool for larger
    # modules. Adding a command at the end preserves all existing offsets.
    overflow = 96
    spare = []
    for index, spec in enumerate(args.cmd):
        if ":" in spec:
            host_path, dest_name = spec.split(":", 1)
        else:
            host_path = spec
            dest_name = os.path.basename(spec)
        with open(host_path, "rb") as f:
            data = f.read()
        start = command_base + index
        end = start + 1
        if start < 96 and len(data) > block * SEC_SIZE:
            spare.append(start)
        if start >= 96 and spare and len(data) <= block * SEC_SIZE:
            start = spare.pop(0)
            end = start + 1
        if start >= 96 or len(data) > block * SEC_SIZE:
            start = overflow
            overflow += (len(data) + block * SEC_SIZE - 1) // (block * SEC_SIZE)
            end = overflow
        rbf.add_file(cmds_fd, dest_name, data, att=0x3F, data_lsn=location(start, end, len(data)))
    if args.usb_layout and not args.compact and rbf.next_lsn > 4 * block:
        raise ValueError("USB directory metadata exceeds reserved area")

    rbf.save(args.output)
    print(f"Created RBF disk image {args.output} ({args.sectors * SEC_SIZE} bytes, {args.sectors} sectors)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
