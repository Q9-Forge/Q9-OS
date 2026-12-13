# RBF format decoding

The shared C decoder handles classic OS-9 RBF and little-endian OS-9000 RBF
identification blocks, file descriptors, segment entries and directory entries.
It checks bounds and validates OS-9000 file-descriptor parity.

The 32-bit file manager (file `rbf32`, module `rbf`; x86, ESP32) detects both formats on opening a volume. On classic volumes it
honours the cluster size (`DD_BIT`, any value from 1): the bitmap has one bit per cluster,
segments count sectors. A growing file first uses the rest of its last cluster, then a
new cluster (merged into the last segment when it follows directly); a new descriptor
gets a cluster of its own; delete frees every cluster of the file once. With 512-byte
sectors this covers the full classic range of 2^24 sectors (8 GiB); before, only one bit
per sector worked, i.e. about 256 MiB. `tests/manager_classic_test.c` checks cluster
sizes 1, 2 and 3. On OS-9000 volumes
(512-byte blocks only) it opens, reads, creates files and directories, writes and
deletes; SetStat supports SS_Size (shrink sets the size, growth appends zeros) and
SS_Rename, other codes report an unknown service. New files start as small
files (data inside the file descriptor, `FD_SMALLFILE`) and move into data blocks when
they grow; a new directory gets `..` and `.` and raises the link count of its parent.
Deleting a directory requires it to be empty; a file with further hard links only
loses its entry. New files get group and owner of the creating process, the permissions
0x777 and the current time (`Q$Time`, seconds since 1970) in all time stamps; on volumes
whose `rid_flags` lacks `RID_FLAG_EPOCH` (OS-9000 V1) the stamps count from 1980, as the
original does (`disk_format` 2). Q9-Tools `dir` shows them as from 1970. Writes,
SS_Size and changes of a directory set `fd_mtime` and `fd_utime` (at most one extra
descriptor write per second); `fd_atime` is not updated on reads, which would cost a
write per read. The 68k file manager `rbf` is unchanged. OS-9000 directory reads expose native 64-byte
entries; Q9-Tools `dir` understands both layouts. Other consumers written for classic
32-byte entries need adaptation. The x86 and ESP32 builds include the decoder; the
ESP32 build of the 32-bit manager brings its own call0 `__bswapsi2` (`rbf_esp32/bswap.c`).

From the repository root, run `manager/rbf/tests/run_format_tests.sh`. Set
`RBF_TOOL` to the host `rbf` tool if Q9-Tools is not a sibling checkout.
The script creates disposable images and tests both format decoders and the
32-bit manager code using a file-backed fake block driver. When the `rbf` tool has the
`check` command (Q9-Tools branch `feature/rbf-check`), the image written by the manager
must also pass `rbf check`; the QEMU write test does the same.

For a populated OS-9000 volume and a Q9 x86 boot pair (built with
`Q9X_SYSGO_PARAMS=once`), run:

```sh
python3 manager/rbf/tests/qemu_os9000_read.py q9boot.elf Q9Boot disk.img
python3 manager/rbf/tests/qemu_os9000_write.py q9boot.elf Q9Boot copy-of-disk.img path/to/rbf
```

The write test changes the image: in Q9 it sets the clock (`setime`, checked in the
time stamps of the image and in `dir -e`), creates a directory, copies a small file
and a file of several segments, lists them, creates and deletes a file, overwrites an
existing file (SS_Size) and renames one (SS_Rename); the host tool
`rbf` then extracts the volume and compares the contents.

The host tests (`manager_fs_test.c`) create, write, read and delete through the
manager functions: growth from the descriptor into data blocks, case-insensitive
duplicate names, directories larger than the descriptor, the not-empty check, link
counts, the bitmap balance after create and delete, owner and time stamps, and files
of more than one descriptor block (80 segments by interleaved growth of two files,
overwrites in both blocks, failures while adding a continuation descriptor);
`rbf extract` then reads the result independently.

Limits: like the classic path, the writer relies on the kernel running one manager
service at a time; it has no locking of its own. A failed block write in the middle
of an update can leave a reserved block (see below); there is no consistency check
or recovery yet. Sparse writes past the end are refused.

A file whose last descriptor block has no free segment slot gets a continuation
descriptor: `fd_sync`, parity and segments as in the root, `link_prev` to the previous
block, `link_next` back to the root, whose `link_prev` points to the last block. The
information section of a continuation descriptor is zero; the documentation says it is
only valid in the root (what the original RBF writes there is not known). Write order:
data block, new descriptor, `link_next` of the previous block (this publishes it), then
`link_prev` of the root. Deepest manager stack (write that appends a descriptor) is about
6.5 KiB on ESP32 (`-fstack-usage`), within the 16 KiB kernel stack of a process.

If a descriptor write fails after block allocation, the writer reads the descriptor
back. It releases the new block only if the descriptor is bytewise unchanged. If the
read fails or the descriptor has changed (including a torn write), the block remains
reserved to avoid freeing referenced data. A failed bitmap rollback may also leave a
reserved block.
