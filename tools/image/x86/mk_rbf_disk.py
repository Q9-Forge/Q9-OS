#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         mk_rbf_disk.py
#
# Description:  Generates a standard Q9 RBF disk image (512-byte sectors) with LSN 0
#               identification sector, allocation bitmap, root directory and arbitrary nested
#               directories/files. Pure Python, zero third-party/reference binaries.
# Owner:        gud / afoe
# Version:      0.12
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
# 26-12-07| 0.11| Populate /dd/SYS/startup and /dd/SYS/password (step 3)                   | gud
# 26-12-12| 0.12| --tree: whole /dd tree of tools/image/q9tree.py (text with CR line ends) | afoe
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
    ap.add_argument("--q9boot", help="Store the kernel-first module stream as /dd/q9boot")
    ap.add_argument("--tree", help="Add a whole /dd tree of tools/image/q9tree.py (uses <tree>.manifest: "
                                   "text files get CR line ends, programs execute permission)")
    args = ap.parse_args()

    rbf = RbfImage(args.sectors, args.volume)
    dirs = {"": rbf.root_fd}
    added = set()

    def directory(path: str) -> int:
        """File descriptor sector of a directory below /dd, created on first use."""
        if path not in dirs:
            parent, _, name = path.rpartition("/")
            dirs[path] = rbf.mkdir(directory(parent), name)
        return dirs[path]

    cmds_fd = directory("CMDS")
    sys_fd = directory("SYS")

    if args.tree:
        tree = args.tree.rstrip("/")
        with open(tree + ".manifest") as f:
            entries = [line.split(" ", 3) for line in f.read().splitlines() if line]
        for kind, place, _size, _note in entries:
            if kind == "d":
                directory(place)
                continue
            with open(os.path.join(tree, place), "rb") as f:
                data = f.read()
            if kind == "t":
                data = data.replace(b"\r\n", b"\r").replace(b"\n", b"\r")
            parent, _, name = place.rpartition("/")
            rbf.add_file(directory(parent), name, data, att=0x3F if kind == "x" else 0x1B)
            added.add(place.upper())

    if "SYS/MOTD" not in added:
        rbf.add_file(sys_fd, "motd", b"Welcome to Q9-OS/x86 pure Q9 system!\r")
    if "SYS/STARTUP" not in added:
        rbf.add_file(
            sys_fd,
            "startup",
            b"* Q9-OS/x86 startup procedure\r"
            b"list /dd/SYS/motd\r"
            b"date\r"
            b"echo Q9-OS/x86 startup complete\r",
        )
    if "SYS/PASSWORD" not in added:
        rbf.add_file(
            sys_fd,
            "password",
            b"# user,pass,grp.usr,prio,execdir,datadir,shell\r"
            b"root,,0.0,128,/dd/CMDS,/dd,q9sh\r"
            b"guest,q9,0.10,128,/dd/CMDS,/dd,q9sh\r",
        )
    if args.q9boot and "Q9BOOT" not in added:
        with open(args.q9boot, "rb") as f:
            rbf.add_file(rbf.root_fd, "q9boot", f.read())

    for spec in args.cmd:
        if ":" in spec:
            host_path, dest_name = spec.split(":", 1)
        else:
            host_path = spec
            dest_name = os.path.basename(spec)
        with open(host_path, "rb") as f:
            data = f.read()
        if "CMDS/" + dest_name.upper() in added:
            continue  # already in the tree
        rbf.add_file(cmds_fd, dest_name, data, att=0x3F)

    rbf.save(args.output)
    print(f"Created RBF disk image {args.output} ({args.sectors * SEC_SIZE} bytes, {args.sectors} sectors)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
