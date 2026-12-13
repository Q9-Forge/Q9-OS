#!/usr/bin/env python3
"""Extract a file by path from the simple Q9 RBF image format used by mk_rbf_disk.py."""
import sys
from pathlib import Path

SECTOR = 512
SEGMENTS = 16


class Rbf:
    def __init__(self, image):
        self.data = Path(image).read_bytes()
        if len(self.data) < SECTOR or len(self.data) % SECTOR:
            raise ValueError("not a whole-sector RBF image")
        self.sectors = len(self.data) // SECTOR
        self.root_fd = int.from_bytes(self.data[8:11], "big")

    def sector(self, lsn):
        if lsn < 0 or lsn >= self.sectors:
            raise ValueError(f"LSN {lsn} is outside the disk image")
        start = lsn * SECTOR
        return self.data[start:start + SECTOR]

    def file(self, fd_lsn):
        fd = self.sector(fd_lsn)
        size = int.from_bytes(fd[9:13], "big")
        result = bytearray()
        for at in range(SEGMENTS, SECTOR - 4, 5):
            first = int.from_bytes(fd[at:at + 3], "big")
            count = int.from_bytes(fd[at + 3:at + 5], "big")
            if count == 0:
                break
            for lsn in range(first, first + count):
                result.extend(self.sector(lsn))
                if len(result) >= size:
                    return bytes(result[:size])
        if size:
            raise ValueError(f"file descriptor {fd_lsn} has incomplete extents")
        return b""

    @staticmethod
    def name(entry):
        out = bytearray()
        for byte in entry[:28]:
            if byte & 0x80:
                out.append(byte & 0x7F)
                break
            if byte == 0:
                break
            out.append(byte)
        return out.decode("ascii")

    def child(self, dir_fd, wanted):
        fd = self.sector(dir_fd)
        size = int.from_bytes(fd[9:13], "big")
        data = bytearray()
        for at in range(SEGMENTS, SECTOR - 4, 5):
            first = int.from_bytes(fd[at:at + 3], "big")
            count = int.from_bytes(fd[at + 3:at + 5], "big")
            if count == 0:
                break
            for lsn in range(first, first + count):
                data.extend(self.sector(lsn))
                if len(data) >= size:
                    break
            if len(data) >= size:
                break
        for at in range(0, min(size, len(data)), 32):
            entry = data[at:at + 32]
            name = self.name(entry)
            if name.casefold() == wanted.casefold():
                return int.from_bytes(entry[29:32], "big")
        raise FileNotFoundError(f"/dd/{wanted} not found")

    def read_path(self, path):
        parts = [part for part in path.replace("\\", "/").split("/") if part]
        if not parts or parts[0].casefold() != "dd":
            raise ValueError("RBF path must start with /dd")
        current = self.root_fd
        for component in parts[1:-1]:
            current = self.child(current, component)
        leaf = parts[-1]
        fd_lsn = self.child(current, leaf)
        fd = self.sector(fd_lsn)
        if fd[0] & 0x80:
            raise IsADirectoryError(path)
        return self.file(fd_lsn)


def main():
    if len(sys.argv) != 4:
        raise SystemExit("usage: extract_rbf_file.py disk.img /dd/SYS/file output")
    image, disk_path, output = sys.argv[1:]
    try:
        data = Rbf(image).read_path(disk_path)
    except (FileNotFoundError, IsADirectoryError, ValueError) as error:
        raise SystemExit(f"cannot extract {disk_path}: {error}") from None
    Path(output).write_bytes(data)
    print(f"extracted {disk_path} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
