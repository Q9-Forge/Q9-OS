# Q9 PC installer preview

For local testing pending redistribution review. Tested on disposable QEMU disks only.
Back up the target and retain a recovery disk before any hardware trial.

## Choose an image

Both USB images run the same 32-bit Q9 installer from RAM. Choose the installed
system by filename. An x86-64 installation requires a 64-bit CPU.

| Image | Installed root | BIOS files at partition root | Boot modules |
| --- | --- | --- | --- |
| Q9-x86.img.gz | /h0 | q9bios.sys, q9ram.sys | 40 |
| Q9-x86-64.img.gz | /h0/Q9X64 | q964bios.sys, q964ram.sys | 19 |

The 32-bit SATA loader still requires its full boot inventory. The 64-bit
profile loads additional modules from MODULES. The two ABIs have separate
commands and modules. Neither image provisions personal keys or credentials.

## Check the destination

Use legacy BIOS, AHCI SATA with LBA48 and 512-byte logical sectors, and
the first disk (/hd0). UEFI-only boot and NVMe are unsupported. The installer
does not partition or resize disks. It requires a valid GPT with exactly one
partition named Q9 of type A70B04BE-9CB2-59EF-80F6-1B485BDC6163.
The partition must fit within the first 2 TiB. Foreign boot code such as
GRUB is refused. The partition type above is **not** the installation ID.

1. In the download folder run `shasum -a 256 -c SHA256SUMS`. Decompress the
   selected gzip file and write the resulting image to a spare USB stick
   with a disk imager. This overwrites the stick. Select it in the BIOS boot menu.
2. At `q9$` run `install`. Check the disk, partition layout, target size and
   installation path. `install status` gives a read-only report without a menu.
3. Only for a newly prepared blank Q9 partition, cancel the menu and run
   `q9format ID` with the full unique partition ID shown by Q9. Formatting
   is destructive and outside rollback. Then run `install` again.
4. Choose **1 Fresh** for a new installation or **2 Upgrade** to update an
   existing system. Select **1** for the single eligible Q9 target. This is
   the menu number, independent of its GPT partition number.
5. Check the operation and target. Type **YES** to write or press Return
   to cancel. Wait for verification. Boot the internal disk without USB
   and test the system.
6. Boot the same USB again. Choose **6 Finalize** only when satisfied.
   This deletes rollback backups. Keep the USB until cleanup completes.

You can also type `install upgrade` or another operation directly and
follow the target prompt. Verify is read-only. For scripts, supplying the
full unique partition ID after an operation bypasses interactive confirmation.

## Maintenance and recovery

- `install upgrade` replaces managed files on a recognized installation.
  `install repair` also allows a missing q9boot. Both require SYS/q9ready.
  Existing startup is retained and checked for presence. Local files outside
  the package, including keys, stay in place. Back up edits to managed files.
- Files are staged and checked before activation. Activation changes the
  first 440 bytes of sector zero, preserving the remaining 72 bytes. Leave
  BIOS files in place because boot uses their physical sectors.
- If installation fails or is interrupted, boot the same USB and run
  `install rollback` before retrying. This restores the saved boot code
  and managed files. New directories can remain. If cleanup has already
  started, resume with `install finalize`. Never delete the journal by hand.
  Rollback cannot recover a torn sector write or a corrupted FAT volume.

## Update just the x86-64 display loader

An already installed x86-64 system can use an installer built with
`--native64 --1080p-loader`. It applies the widescreen BIOS loader, its
matching boot bundle and console fonts. It uses separate BIOS files and
rollback records so an earlier full-system rollback stays available.

Use `install status`, `install upgrade` and `install verify` from the
loader installer. To undo the loader update, boot the same installer and
run `install rollback`. Resolve the loader transaction before using
the earlier full-system rollback.

## Rebuild and test from Q9-OS

Use a clean 32-bit recovery build and a clean SATA target build. The output
directory must be new. For a 32-bit target omit --native64 on both commands.

```sh
python3 tools/image/x86/installer.py RECOVERY TARGET OUT --native64
python3 tools/image/x86/test_installer.py OUT TARGET --native64
```

The test creates a temporary virtual disk. Repeat with one additional flag
at a time for --maintenance, --interrupted or --invalid.
