# qata – ATA/CF driver for RBF

Driver for ATA disks and CompactFlash in True-IDE mode (PIO, polling),
written in C for QCC (`modul driver`), module name `qata`. It is based on
the public ATA/ATAPI and CF+ specifications.

German version: [README_de.md](README_de.md)

## Features

- 8- or 16-bit data bus, byte order of the data words selectable
- Register stride adjustable, because boards wire the ATA registers
  differently
- Master/slave
- MBR partition 1..4, or the whole disk (partition 0 or no valid MBR;
  size from IDENTIFY, LBA28)
- Bounds check against the partition size; start = partition start +
  LSN offset from the descriptor
- Logical sector size from `PD_SSize` of the descriptor (`SS_VarSect`): 512 directly, 256 by deblocking
  (read-modify-write)
- PIO mode via SET FEATURES (descriptor, 0 = do not set)
- After reading LSN 0 the first 21 bytes are copied into the drive table
- GetStat `Size`, SetStat `Reset`; other codes return `QErr$UnkSvc`

Errors: `QErr$Unit`, `QErr$Sect`, `QErr$Read`, `QErr$Write`,
`QErr$NotRdy`, `QErr$BTyp`, `QErr$UnkSvc`.

## Device descriptor

The DevCon field (16 bits at offset `0x3C`, relative to the descriptor)
points to these constants:

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | bus16 (0 = 8 bit, 1 = 16 bit) |
| 1 | 1 | stride (distance of the ATA registers in bytes, 0 counts as 1) |
| 2 | 1 | drive (0 = master, 1 = slave) |
| 3 | 1 | partition (0 = whole disk, 1..4) |
| 4 | 1 | flags (2 = swap data word; 1 = interrupt and 4 = multi-sector are reserved but not implemented) |
| 5 | 1 | pio_mode (0 = do not set, 1..5 = PIO mode 0..4) |
| 8 | 4 | lsn_offset (added to the partition start) |

`tools/mkdesc.py` builds descriptor modules without an assembler, e.g.
for a slave:

```sh
python3 tools/mkdesc.py q1 qata port=0xFFFFE000 drv=1 devcon=000101000000000000000000 -o q1
```

Static storage: 576 bytes; the first 16 bytes belong to the file
manager.

## Build and test

```sh
export Q9SDK=/path/to/Q9SDK
qmake             # build/qata and the board descriptor build/q0 (build.sh)
qmake test        # host test (tests/run_tests.sh)
qmake clean
```

`qmake` also works from the repository root or from `driver/`, which
builds every listed driver. Without qmake: `sh build.sh` and
`sh tests/run_tests.sh`.

The test builds the driver, the Musashi 68000 emulator, the test program
and the descriptor `tests/build/qtest_desc`, and runs the driver against a
simulated ATA device (`tests/qata_test.c`): six configurations, a disk
without MBR, the PIO mode and the real descriptor module, 90 checks in
all.

## Open

- Interrupt mode and READ/WRITE MULTIPLE (only reserved as flags)
- Run in the Q9-Flux boot and on the board
- Check the `Size` result and the code `DevNm` against the RBF behaviour
- Timeout by a counting loop, not by the clock
