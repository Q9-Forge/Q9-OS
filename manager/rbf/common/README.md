# RBF format decoding

The shared C decoder handles classic OS-9 RBF and little-endian OS-9000 RBF
identification blocks, file descriptors, segment entries and directory entries.
It checks bounds and validates OS-9000 file-descriptor parity.

The 32-bit manager detects both formats on opening a volume. OS-9000 support is
currently **read-only**, requires 512-byte blocks, and permits path lookup and
reading inline or segmented files. It rejects create, delete, write and setstat
operations on OS-9000 volumes. The 68k manager is unchanged. OS-9000 directory
reads expose native 64-byte entries; Q9-Tools `dir` understands both layouts.
Other consumers written for classic 32-byte entries need adaptation. The 32-bit port and ESP32 build include the format decoder;
the x86 build, host tests and an OS-9000 read-only QEMU test have been exercised.
The ESP32 build has not yet been tested.

From the repository root, run `manager/rbf/tests/run_format_tests.sh`. Set
`RBF_TOOL` to the host `rbf` tool if Q9-Tools is not a sibling checkout.
The script creates disposable images and tests both format decoders and the
32-bit manager using a file-backed fake block driver.

For a populated OS-9000 volume and a Q9 x86 boot pair, run:

```sh
python3 manager/rbf/tests/qemu_os9000_read.py q9boot.elf Q9Boot disk.img
```

Experimental OS-9000 write primitives live in `rbf_32/q9rbf_os9000_write.h`.
The host tests exercise bitmap allocation and release, descriptor parity,
block allocation, inline-file growth, directory entry insertion and writes across
block boundaries. These primitives are not linked to the manager dispatch:
creating file descriptors, deleting directory entries, multi-descriptor updates,
write failure recovery and end-to-end
filesystem consistency remain unfinished. OS-9000 volumes remain read-only.

If a descriptor write fails after block allocation, the experimental writer reads
the descriptor back. It releases the new block only if the descriptor is bytewise
unchanged. If the read fails or the descriptor has changed (including a torn
write), the block remains reserved to avoid freeing referenced data. A later
filesystem consistency check is still needed for those ambiguous cases. This
requires exclusive serialization of allocation and descriptor updates; the
experimental writer is not yet connected to a locking scheme. A failed bitmap
rollback may also leave a reserved block. Do not enable the writer until the
remaining gaps and recovery paths are implemented and tested.
