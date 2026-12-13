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
import struct
import sys

SEC_SIZE = 512
DIR_ENT_SIZE = 32
FD_SEG_OFF = 16
ATT_DIR = 0x80


def encode_name(name: str, length: int) -> bytes:
    raw = name.encode("ascii")[:length]
    buf = bytearray(length)
    buf[: len(raw)] = raw
    if raw:
        buf[len(raw) - 1] |= 0x80
    return bytes(buf)


class RbfImage:
    def __init__(self, sectors: int, vol_name: str):
        self.sectors = sectors
        self.map_bytes = (sectors + 7) // 8
        self.map_secs = (self.map_bytes + SEC_SIZE - 1) // SEC_SIZE
        self.img = bytearray(sectors * SEC_SIZE)
        self.next_lsn = 1 + self.map_secs

        # Mark LSN 0 and bitmap sectors as allocated.
        for s in range(1 + self.map_secs):
            self._mark_used(s)

        # Allocate root directory FD + initial data sector.
        self.root_fd = self._alloc_sector()
        root_data = self._alloc_sector()
        self._init_dir(self.root_fd, self.root_fd, root_data)

        # Write LSN 0 identification sector.
        idsec = bytearray(SEC_SIZE)
        idsec[0:3] = self.sectors.to_bytes(3, "big")
        struct.pack_into(">H", idsec, 0x04, self.map_bytes)
        struct.pack_into(">H", idsec, 0x06, 1)  # DD_BIT = 1 sector/cluster
        idsec[0x08:0x0B] = self.root_fd.to_bytes(3, "big")
        idsec[0x1F:0x3F] = encode_name(vol_name, 32)
        struct.pack_into(">H", idsec, 0x68, SEC_SIZE)
        self._write_sec(0, idsec)

    def _mark_used(self, lsn: int) -> None:
        byte_idx = lsn >> 3
        bit_mask = 0x80 >> (lsn & 7)
        sec_idx = 1 + (byte_idx // SEC_SIZE)
        off = byte_idx % SEC_SIZE
        self.img[sec_idx * SEC_SIZE + off] |= bit_mask

    def _alloc_sector(self) -> int:
        while self.next_lsn < self.sectors and self.img[SEC_SIZE + self.next_lsn // 8] & (0x80 >> (self.next_lsn & 7)):
            self.next_lsn += 1
        if self.next_lsn >= self.sectors:
            raise RuntimeError("RBF image out of space")
        lsn = self.next_lsn
        self.next_lsn += 1
        self._mark_used(lsn)
        return lsn

    def _read_sec(self, lsn: int) -> bytearray:
        off = lsn * SEC_SIZE
        return bytearray(self.img[off : off + SEC_SIZE])

    def _write_sec(self, lsn: int, data: bytes) -> None:
        off = lsn * SEC_SIZE
        self.img[off : off + SEC_SIZE] = data

    def _init_dir(self, fd_lsn: int, parent_fd: int, data_lsn: int) -> None:
        dsec = bytearray(SEC_SIZE)
        dsec[0:28] = encode_name("..", 28)
        dsec[29:32] = parent_fd.to_bytes(3, "big")
        dsec[32:60] = encode_name(".", 28)
        dsec[61:64] = fd_lsn.to_bytes(3, "big")
        self._write_sec(data_lsn, dsec)

        fd = bytearray(SEC_SIZE)
        fd[0] = ATT_DIR | 0x3F
        fd[8] = 1
        struct.pack_into(">I", fd, 0x09, 64)
        fd[FD_SEG_OFF : FD_SEG_OFF + 3] = data_lsn.to_bytes(3, "big")
        struct.pack_into(">H", fd, FD_SEG_OFF + 3, 1)
        self._write_sec(fd_lsn, fd)

    def _add_dir_entry(self, dir_fd_lsn: int, name: str, child_fd_lsn: int) -> None:
        fd = self._read_sec(dir_fd_lsn)
        dsize = struct.unpack_from(">I", fd, 0x09)[0]
        sector_index, offset = divmod(dsize, SEC_SIZE)
        data_lsn = None
        for entry in range(FD_SEG_OFF, SEC_SIZE - 4, 5):
            first = int.from_bytes(fd[entry:entry+3], "big")
            count = int.from_bytes(fd[entry+3:entry+5], "big")
            if not count:
                data_lsn = self._alloc_sector()
                fd[entry:entry+3] = data_lsn.to_bytes(3, "big")
                fd[entry+3:entry+5] = (1).to_bytes(2, "big")
                break
            if sector_index < count:
                data_lsn = first + sector_index
                break
            sector_index -= count
        if data_lsn is None:
            raise RuntimeError("directory segment table full")
        dsec = self._read_sec(data_lsn)
        dsec[offset:offset+28] = encode_name(name, 28)
        dsec[offset+29:offset+32] = child_fd_lsn.to_bytes(3, "big")
        self._write_sec(data_lsn, dsec)
        struct.pack_into(">I", fd, 0x09, dsize + DIR_ENT_SIZE)
        self._write_sec(dir_fd_lsn, fd)

    def mkdir(self, parent_fd: int, name: str) -> int:
        fd_lsn = self._alloc_sector()
        data_lsn = self._alloc_sector()
        self._init_dir(fd_lsn, parent_fd, data_lsn)
        self._add_dir_entry(parent_fd, name, fd_lsn)
        return fd_lsn

    def add_file(self, parent_fd: int, name: str, content: bytes, att: int = 0x3F, data_lsn: int = None) -> int:
        fd_lsn = self._alloc_sector()
        fd = bytearray(SEC_SIZE)
        fd[0] = att
        fd[8] = 1
        struct.pack_into(">I", fd, 0x09, len(content))
        nsecs = (len(content) + SEC_SIZE - 1) // SEC_SIZE
        if nsecs > 0:
            if data_lsn is None:
                sectors = [self._alloc_sector() for _ in range(nsecs)]
            else:
                first_lsn = data_lsn
                if first_lsn < 0 or first_lsn + nsecs > self.sectors:
                    raise RuntimeError("fixed file extent outside disk")
                for lsn in range(first_lsn, first_lsn + nsecs):
                    if self.img[SEC_SIZE + lsn // 8] & (0x80 >> (lsn & 7)):
                        raise RuntimeError("fixed file extent overlaps allocated data")
                for lsn in range(first_lsn, first_lsn + nsecs):
                    self._mark_used(lsn)
                sectors = list(range(first_lsn, first_lsn + nsecs))
            segments = []
            for lsn in sectors:
                if segments and lsn == segments[-1][0] + segments[-1][1] and segments[-1][1] < 65535:
                    segments[-1][1] += 1
                else:
                    segments.append([lsn, 1])
            if len(segments) > (SEC_SIZE - FD_SEG_OFF) // 5:
                raise RuntimeError("file segment table full")
            for i, lsn in enumerate(sectors):
                chunk = bytearray(SEC_SIZE)
                part = content[i * SEC_SIZE : (i + 1) * SEC_SIZE]
                chunk[: len(part)] = part
                self._write_sec(lsn, chunk)
            for i, (first, count) in enumerate(segments):
                at = FD_SEG_OFF + i * 5
                fd[at:at+3] = first.to_bytes(3, "big")
                struct.pack_into(">H", fd, at+3, count)
        self._write_sec(fd_lsn, fd)
        self._add_dir_entry(parent_fd, name, fd_lsn)
        return fd_lsn

    def save(self, path: str) -> None:
        with open(path, "wb") as f:
            f.write(self.img)


def main() -> int:
    ap = argparse.ArgumentParser(description="Create a pure Q9 RBF disk image.")
    ap.add_argument("-o", "--output", required=True, help="Output raw disk image path")
    ap.add_argument("--sectors", type=int, default=4096, help="Total 512-byte sectors (default 4096 = 2 MiB)")
    ap.add_argument("--volume", default="Q9X86", help="Volume name")
    ap.add_argument("--cmd", action="append", default=[], help="Add module file into /dd/CMDS (host_path[:dest_name])")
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
        if not args.usb_layout:
            return None
        if size > (limit - first) * block * SEC_SIZE:
            raise ValueError(f'file exceeds USB layout blocks [{first}, {limit})')
        return first * block

    cmds_fd = rbf.mkdir(rbf.root_fd, "CMDS")
    sys_fd = rbf.mkdir(rbf.root_fd, "SYS")

    font_command = b""
    if args.console_font:
        fonts = rbf.mkdir(sys_fd, "FONTS")
        with open(args.console_font, "rb") as stream:
            data = stream.read()
            rbf.add_file(fonts, "console.fnt", data, data_lsn=location(4, 12, len(data)))
        font_command = b"merge /dd/SYS/FONTS/console.fnt >/term\r"
    motd = b"Welcome to Q9-OS/x86 pure Q9 system!\r"
    if args.serial_shell:
        motd += b"USB boot   /term PC    /t0 COM1 115200   /dd RAM disk\r"
    rbf.add_file(sys_fd, "motd", motd)
    rbf.add_file(
        rbf.root_fd if args.serial_shell else sys_fd,
        "startup",
        b"* Q9-OS/x86 startup procedure\r"
        + font_command + b"list /dd/SYS/motd\r"
        b"date\r"
        b"echo Q9-OS/x86 startup complete\r"
        + (b"q9sh <>>>/t0 &\r" if args.serial_shell else b""),
    )
    rbf.add_file(
        sys_fd,
        "password",
        b"# user,pass,grp.usr,prio,execdir,datadir,shell\r"
        b"root,,0.0,128,/dd/CMDS,/dd,q9sh\r"
        b"guest,q9,0.10,128,/dd/CMDS,/dd,q9sh\r",
    )
    if args.q9boot:
        with open(args.q9boot, "rb") as f:
            data = f.read()
            rbf.add_file(rbf.root_fd, "q9boot", data, data_lsn=location(12, 32, len(data)))

    # One 16 KiB block per command, with a separate pool for larger
    # modules. Adding a command at the end preserves all existing offsets.
    overflow = 96
    for index, spec in enumerate(args.cmd):
        if ":" in spec:
            host_path, dest_name = spec.split(":", 1)
        else:
            host_path = spec
            dest_name = os.path.basename(spec)
        with open(host_path, "rb") as f:
            data = f.read()
        start = 32 + index
        end = start + 1
        if start >= 96 or len(data) > block * SEC_SIZE:
            start = overflow
            overflow += (len(data) + block * SEC_SIZE - 1) // (block * SEC_SIZE)
            end = overflow
        rbf.add_file(cmds_fd, dest_name, data, att=0x3F, data_lsn=location(start, end, len(data)))
    if args.usb_layout and rbf.next_lsn > 4 * block:
        raise ValueError("USB directory metadata exceeds reserved area")

    rbf.save(args.output)
    print(f"Created RBF disk image {args.output} ({args.sectors * SEC_SIZE} bytes, {args.sectors} sectors)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
