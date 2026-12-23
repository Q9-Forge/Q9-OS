# Shared FAT32 file manager

`fatfm.mod` is a Q9 file-manager module (type 13), separate from the kernel and
`sdpi.mod` block driver. FatFs R0.16 implements the FAT layout; `fatfm.c` adapts
Q9 paths, modes, errors, directory records and metadata. Vendored provenance,
pinned revision and licenses are in `vendor/ORIGIN.txt` and the source headers.
The upstream project is https://elm-chan.org/fsw/ff/.

Each instance has its own data area, including FatFs globals and open paths.
On the Pi 400 its code runs through the same x28-preserving EL1 context gate as
native drivers. IOMan submits owned file-operation jobs through that gate.
Operations are synchronous and serialized; file-manager and block-driver
callbacks never escape their instance context. The file job and block driver contracts live in
`include/q9filejob.h` and `include/q9driver.h`.

## Device and mount

`kernel/ports/arm64/pi400/native/dd.json` binds `/dd` to `fatfm`, `sdpi`, primary
MBR partition 1, read/write. Partition numbers 1–4 and read-only mode 1 are
supported. `Q9A_DD_CONFIG` can select an alternative descriptor JSON at build
time. Only one disk file-manager attachment is supported by current IOMan.

Mounting is lazy, on the first file operation. The manager accepts primary
partition types 0x0B/0x0C with a validated FAT32 boot sector and 512-byte logical
sectors. It checks the card and partition bounds, then exposes only the volume's
sectors to FatFs. FAT32 with disabled FAT mirroring is currently rejected.
The Pi build excludes formatting. This MBR path does not accept GPT, extended partitions, FAT12/16 or exFAT. `sdinfo` still performs only identification and reads.

The service-block adapter in `service/` translates file manager calls into
the same jobs. Its `Q9_BLOCK_MANAGER_VOLUME` configuration accepts an already bounded
block device with its FAT32 boot sector at relative sector zero. Only the
service build enables FatFs mkfs. Its control path requires a unique partition
ID, owner zero and exclusive use, and refuses an existing boot signature or
ext superblock. It creates a FAT32 volume with two FATs and no inner MBR.

## File semantics

- Q9 open/create, exclusive create, append, read/write and line I/O, seek, close,
  mkdir, delete and directory changes use ordinary IOMan paths.
- Directory reads synthesize 32-byte OS-9 records with 29-byte names and opaque
  24-bit entry IDs. SS.FD/SS.FDInf supply attributes, size and FAT modification
  time. Directory IDs are enumeration ordinals; do not retain them across edits.
- FAT long filenames are enabled. Existing Q9 IOMan accepts ASCII pathnames.
  Directory names longer than 29 characters, or containing non-ASCII characters,
  use their FAT short-name alias instead of being truncated. Long ASCII names
  can still be opened directly within the 255-character path limit.
- FAT read-only maps to Q9 write permission; owner/group permissions and ownership
  cannot be represented. Execute permission is synthesized for Q9 module loading.
  Concurrent writers and deletion of open objects are denied by FatFs locks.
- Seeking past EOF does not itself resize a file. Writes and SS.Size extension
  zero-fill the newly exposed region; files are limited to 4 GiB minus one byte.
- Writes, truncation and creation synchronize before success is returned. A
  storage error makes the mount fail closed until reboot. This is not a journaled
  filesystem and does not promise crash-atomic multi-sector changes.
- There is no native RTC yet. New/modified FAT timestamps use 1980-01-01. Existing
  timestamps are preserved by reads. On clean FAT32 volumes the first free-space query
  uses the FSInfo count if its signatures and range are valid. Missing,
  zero, impossible or dirty-volume counts require a FAT scan. The next
  allocation hint is ignored. A stale but plausible count on a volume
  marked clean can give an inaccurate result until filesystem repair.

The file manager does not install persistent Q9 boot updates. It provides file
access to the existing boot partition so that can be implemented separately.

## Verification

From the repository root:

```sh
python3 kernel/ports/arm64/tests/fatfm/manager_test.py
PATH=/Volumes/Lagniappe/Projects/llvm/llvm-mc6809/llvm/build/bin:$PATH \
  python3 kernel/ports/arm64/tests/fatfm/native_test.py
```

The host test uses sanitizers and a disposable MBR/FAT32 image, verifies data after
reopening, checks both FAT copies and every allocation chain, checks partition
guards, and runs `fsck_msdos -n`/`fsck.fat -n` when available. Invalid volumes and
injected write failures are also covered. The native test executes the actual
packaged file-manager module through IOMan on QEMU AArch64, including private
state, directory metadata, dup/chdir and preservation of the caller's x28.

On the Pi, install the generated USB package, then begin with `dir /dd` and
`dir -e /dd`. Native SD initialization is confirmed on the Pi 400; FAT32 directory/file
hardware verification is still pending.
