"""Package the Mac Pro first-boot loader in a GPT/FAT32 USB disk image."""

import argparse
from pathlib import Path
import struct
import sys
import tempfile
import uuid
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "packaging"))
from release import fat

SECTOR = 512
ESP_START = 2048
ESP_TYPE = uuid.UUID("c12a7328-f81f-11d2-ba4b-00a0c93ec93b")


def build_image(loader, output):
    binary = loader.read_bytes()
    pe = int.from_bytes(binary[60:64], "little")
    if binary[:2] != b"MZ" or binary[pe:pe+6] != b"PE\0\0\x4c\x01":
        raise ValueError("Expected an IA32 PE executable")

    with tempfile.TemporaryDirectory(prefix="q9-macpro-esp-") as tmp:
        volume = fat({"EFI/BOOT/BOOTIA32.EFI": binary}, Path(tmp))
        with volume.open("rb") as source:
            start, sectors = struct.unpack_from("<II", source.read(SECTOR), 454)
            esp_end = ESP_START + sectors - 1
            last = esp_end + 33
            mbr = bytearray(SECTOR)
            struct.pack_into("<B3xB3xII", mbr, 446, 0, 0xee, 1, last)
            mbr[447:450] = b"\x00\x02\x00"
            mbr[451:454] = b"\xff\xff\xff"
            mbr[510:] = b"\x55\xaa"

            table = bytearray(128 * 128)
            struct.pack_into("<16s16sQQQ72s", table, 0, ESP_TYPE.bytes_le, uuid.uuid4().bytes_le,
                             ESP_START, esp_end, 0, "EFI System Partition".encode("utf-16le"))
            disk_guid = uuid.uuid4().bytes_le
            with output.open("x+b") as disk:
                disk.truncate((last + 1) * SECTOR)
                disk.write(mbr)
                for lba, other, entries in ((1, last, 2), (last, 1, last - 32)):
                    header = bytearray(92)
                    struct.pack_into("<8sIIIIQQQQ16sQIII", header, 0, b"EFI PART", 0x10000,
                                     len(header), 0, 0, lba, other, 34, esp_end, disk_guid,
                                     entries, 128, 128, zlib.crc32(table))
                    struct.pack_into("<I", header, 16, zlib.crc32(header))
                    disk.seek(lba * SECTOR)
                    disk.write(header)
                    disk.seek(entries * SECTOR)
                    disk.write(table)

                source.seek(start * SECTOR)
                disk.seek(ESP_START * SECTOR)
                remaining = sectors * SECTOR
                while remaining:
                    chunk = source.read(min(remaining, 1024 * 1024))
                    if not chunk:
                        raise ValueError("Truncated FAT32 partition")
                    disk.write(chunk)
                    remaining -= len(chunk)
                disk.seek(ESP_START * SECTOR + 50)
                backup = int.from_bytes(disk.read(2), "little")
                for sector in (0, backup):
                    disk.seek((ESP_START + sector) * SECTOR + 28)
                    disk.write(struct.pack("<I", ESP_START))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("loader", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    build_image(args.loader, args.output)
