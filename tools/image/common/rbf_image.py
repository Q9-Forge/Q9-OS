"""Build Q9 RBF volumes for disk images and mapped flash."""
import struct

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

    def add_file(self, parent_fd: int, name: str, content: bytes, att: int = 0x3F,
                 data_lsn: int = None, *, reserve_bytes: int = 0) -> int:
        """Reserve at least reserve_bytes while recording the actual file length."""
        fd_lsn = self._alloc_sector()
        fd = bytearray(SEC_SIZE)
        fd[0] = att
        fd[8] = 1
        struct.pack_into(">I", fd, 0x09, len(content))
        nsecs = (max(len(content), reserve_bytes) + SEC_SIZE - 1) // SEC_SIZE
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
