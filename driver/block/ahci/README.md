# AHCI block driver

The portable engine in `common/ahci.c` has no CPU, bus discovery or OS service
dependencies. A board supplies a zero-initialized `struct ahci` per SATA port,
sets its unit number, and fills in `host` as described in `common/ahci.h`. The memory
and bus address describe the same 8 KiB contiguous, 1 KiB-aligned DMA mapping.
Use coherent memory or uncached memory for the live command list and received
FIS area. The MMIO callbacks must perform ordered little-endian accesses.
The board owns controller discovery, MMIO mapping, bus mastering, synchronization,
delays and the lifetime of each mapping. Do not share an active port with
another driver.

Native Q9 targets can register `ahci_driver` with the instance as its state.
Start or probe before requesting block info or reading a logical sector. Size
the destination using the reported sector size. Stop before releasing memory.
On a failed stop retain the mapping until the controller is quiescent.
The service-block binding on PC uses the same engine and exposes geometry and
64-bit sector reads through `Q9_SS_MEDIA` and `Q9_SS_SECTOR`. IOMan does
not interpret partition tables. Raw-only devices reject normal file operations.

The default block view is read-only. Calling `ahci_select_q9` after start
validates the protective MBR and both GPT copies. It requires one partition
named `Q9` with type `A70B04BE-9CB2-59EF-80F6-1B485BDC6163`, a unique
nonzero partition ID, zero attributes and no overlapping entries. The supported
layout uses 128 entries of 128 bytes, with arrays at LBA 2 and immediately
before the backup header. Selection changes the native block operations to
partition-relative reads, writes and cache flushes. The controller checks
physical bounds again before issuing WRITE DMA EXT. Raw status reads remain
disk-relative. Stop clears the selection.

Raw reads support 512 through 4096-byte logical sectors. The writable view
requires LBA48 and 512-byte logical sectors. Operations are synchronous, one
command per port, with no hotplug. The PC binding uses the first AHCI controller
on PCI bus zero. Units 0 through 31 identify raw ports. Units 32 through 63
select the corresponding Q9 volume. Both views must share the same descriptor
port so that they share the DMA mapping. Other boards require their own host
binding and AHCI hardware.

Run the simulated controller test from the repository root.

```sh
cc -std=c11 -Iinclude -Wall -Wextra -Werror -fsanitize=address,undefined \
    driver/block/ahci/common/ahci.c driver/block/ahci/tests/test_ahci.c -o /tmp/q9-test-ahci
/tmp/q9-test-ahci
```
