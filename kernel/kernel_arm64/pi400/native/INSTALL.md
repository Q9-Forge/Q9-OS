# Updating SD files from running Q9

Run `usbinstall` at the Q9 prompt, then run the Mac sender:

```sh
python3 kernel/kernel_arm64/pi400/native/install_tool.py kernel/kernel_arm64/build/sdboot
```

Protocol version 4 compares each destination on the Pi by size and CRC32 before
requesting its contents. Unchanged files are skipped without writes or backup
rotation. Both the Mac and Q9 show the file/module name and upload percentage. Q9
refreshes one line using carriage returns; each block acknowledgement carries
that progress text, so it cannot interfere with the transfer framing. Installation
is confirmed after readback and commit. If all files match, the installer returns
without rebooting. Older
receivers require the one-time RAM upgrade below.

The sender installs the command manifest into `/dd/CMDS`, then `q9boot`, then
`q9pi400.img`. It verifies every received file's CRC32 in RAM, writes a `.new`
file, closes and reopens it, and compares every byte before accepting COMMIT.
The receiver renames the current file to `.old`, then renames `.new` into place.
It restores `.old` if the second rename fails and the filesystem still permits
writes. A missing target is a new installation, not an error.

After installation, the default sender uses the existing RAM-update protocol to
start the small SD bootstrap. The bootstrap reads the newly installed q9boot.
No Linux session is needed. `--no-boot` installs files and returns to the current
shell instead. A firmware power-cycle still follows the existing Pi boot config;
this tool does not change config.txt or make Q9 the normal boot target.

## Enabling this on an older Q9 installation

Build a self-contained recovery image with the new receiver and rename support:

```sh
Q9_TOOLS_ROOT=/path/to/Q9-Tools Q9_TINYUSB_ROOT=/path/to/q9-tinyusb \
Q9A_BOARD=pi400 Q9A_BOOT_SOURCE=embedded \
sh kernel/kernel_arm64/build.sh kernel/kernel_arm64/build/usbinstall-recovery
```

1. Run `update` in the old Q9 shell.
2. Send `build/usbinstall-recovery/q9pi400.q9u` with `update_tool.py send`.
3. In the new shell, run `usbinstall`, then run the Mac installer above.

This one-time RAM upgrade supplies the new kernel's generic status-buffer
plumbing, IOMan, fatfm rename support and a resident copy of usbinstall. Later
updates load usbinstall from CMDS. The existing RAM updater remains available.

## Boundaries and failures

usbinstall is an ordinary user program using file and console paths; it does not
access video, keyboard, USB registers or filesystem internals. Its private
`/term` path has echo and case conversion disabled. Printable hex avoids SCF's
control characters; transfers acknowledge each 120-byte block. Ctrl-C cancels a
stalled receiver. The sender selects Q9's verified VID/PID, as the RAM updater does.

Files are limited to 1 MiB. Targets are q9boot, q9pi400.img, or a simple command
name under CMDS. Rename is a Q9 status extension, SS_RENAME (0x5139), on an open
directory: two fixed 64-byte leaf names. fatfm rejects directories as sources,
path traversal, overwrite of existing destinations and open source files.
The kernel only checks the request buffer; IOMan and fatfm handle the operation.

The installation is per file, not an atomic whole-system transaction. Earlier
files may already be installed if a later transfer fails. Do not reboot after an
error until the installation has been retried or the affected `.old` files
restored. FAT32 is not journaled; power loss can interrupt metadata writes. The
SD bootstrap tries q9boot.old only when q9boot is absent, covering the gap
between the two renames. CRC/module validation remains the kernel's job.

## Tests

```sh
python3 kernel/kernel_arm64/tests/install/install_test.py kernel/kernel_arm64/build/sdboot
python3 kernel/kernel_arm64/tests/fatfm/native_test.py kernel/kernel_arm64/build/sdboot
```

The first test connects the real sender, receiver and FAT manager through host
pipes, with a simulated SD block transport and independent FAT-chain checks.
It covers success, bad CRC, truncated transport, invalid paths, disk errors and
replacement rollback. The ARM64 test covers the packaged file manager and IOMan
rename dispatch, including x28 preservation. Physical USB/SD installation still
requires the first hardware run.
