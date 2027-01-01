# Updating SD files from running Q9

Leave the USB serial shell at its prompt and disconnect the Mac terminal
application to release the port. If the system has user accounts, log in there
as `super` first. The Mac sender starts `ddsync` on `/t0`
and sends the handshake. Run this from the repository root.

```sh
python3 tools/image/ddsync.py pi400 kernel/ports/arm64/build/sdboot
```

The Pi and PC share the Q9SYNC1 sender and receiver. Each header carries the
relative path, original size, CRC32 and transmitted size. Matching files skip
both transfer and backup rotation. The sender uses LZ4 when available and
beneficial. Each frame has its own CRC32 and can be retried. The Mac reports
progress. If all files match, the command finishes without rebooting.

The sender installs compiled commands into `/dd/CMDS`, shell procedures into `/dd/SCRIPTS`, the console fonts under
`/dd/SYS/FONTS`, cursor files under `/dd/SYS/CURSORS`, the Pi startup script
at `/dd/startup`, then `q9boot` and `q9pi400.img`. It creates the system directories
when needed and verifies every received file's CRC32 in RAM, writes a `.new`
file, closes and reopens it, and compares every byte before accepting COMMIT.
The receiver renames the current file to `.old`, then renames `.new` into place.
It restores `.old` if the second rename fails and the filesystem still permits
writes. A missing target is a new installation, not an error.

Q9sh searches `/dd/scripts` by default when PATH is unset. A custom PATH
should include this directory to keep short procedure names available.
On upgrades, files already in CMDS take precedence. The installer leaves
old copies alone so local changes survive. Compare any duplicate procedures
before removing the older copies from CMDS.

After installation, the default sender uses the existing RAM-update protocol to
start the small SD bootstrap. The bootstrap reads the newly installed q9boot.
No Linux session is needed. `--no-boot` installs files and returns to the current
shell instead. A firmware power-cycle still follows the existing Pi boot config;
this tool does not change config.txt or make Q9 the normal boot target.

## Migrating an existing SD installation

If the Pi still runs `usbinstall` protocol 4, use the one-time upgrade option.

```sh
python3 tools/image/ddsync.py pi400 kernel/ports/arm64/build/sdboot --bootstrap
```

This uses the old receiver only to install `CMDS/ddsync`. Once the shell
returns, the host starts `ddsync` for the full transfer. New builds omit
`usbinstall`. A live upgrade leaves the old file on disk.

## Upgrading from a single console

For a first installation, mount the SD card on the Mac and back up any custom
startup script. Copy the staged `startup`, `CMDS`, `SCRIPTS`, `SYS`, `q9boot` and `q9pi400.img`
from `build/sdboot/rootfs/DD` to the corresponding paths on the boot partition.
Keep the final carriage return in `startup`. After boot, check for `t0`
in `mdir` and press Return in the serial terminal to check the second shell.

## Boundaries and failures

`ddsync` is an ordinary user program using file and console paths; it does not
access video, keyboard, USB registers or filesystem internals. Its private
`/t0` path (with `/term` fallback) has echo and case conversion disabled. Printable hex avoids SCF's
control characters; transfers acknowledge each 120-byte block. Ctrl-C cancels a
stalled receiver. The sender selects Q9's verified VID/PID, as the RAM updater does.

AGI packages can be up to 2 MiB. All other files are limited to 1 MiB. Targets include q9boot, q9pi400.img, `startup`,
`SYS/FONTS/<name>.fnt`, `SYS/CURSORS/arrow.cur`, `SYS/CURSORS/resize.cur`, `SYS/CURSORS/edges.cur`, `SYS/walk.ike`, a simple name under CMDS or SCRIPTS, `GAMES/<name>.z3` and `GAMES/<name>.agi`.
The receiver creates GAMES as needed. Game names allow 1–24 ASCII letters,
digits, underscores or hyphens. Nested paths are rejected. The OS update
does not include game data. Update older receivers before installing games.

Rename is a Q9 status extension, SS_RENAME (0x5139), on an open
directory: two fixed 64-byte leaf names. fatfm rejects directories as sources,
path traversal, overwrite of existing destinations and open source files.
The kernel only checks the request buffer; IOMan and fatfm handle the operation.

The installation is per file, not an atomic whole-system transaction. Earlier
files may already be installed if a later transfer fails. Do not reboot after an
error until the installation has been retried or the affected `.old` files
restored. FAT32 is not journaled; power loss can interrupt metadata writes. The
SD bootstrap checks the primary before entering the kernel. A missing,
unreadable, truncated or corrupt primary makes it try `q9boot.old` under
the same checks. It never executes `q9boot.new`. If both fail, boot stops.
The kernel still validates the full directory and ABI during startup.

When changing SCF descriptor options, build the kernel, IOMan, SCF,
`scpicns` and all console descriptors together. IOMan and the console
driver compile the descriptor validator into their modules. A mixed build
can pass the loader CRC checks and then fail before either terminal opens.
Check the actual bootfile module set against the tested build before rebooting.

New raw streams store their total byte length at offset `0x64` in the
kernel relocation profile, covered by the kernel module CRC. This detects
truncation exactly between modules. Legacy profiles with zero there still
boot with per-module validation. The standalone `kernel.mod` stays unchanged.

The installer preserves an existing backup if the primary is missing or
invalid. After a backup boot, reinstall a verified primary. This recovery
covers the bootfile up to kernel entry. It does not roll back commands,
the Pi firmware image or failures after control reaches the kernel.
Install the updated `ddsync` and SD bootstrap to get both protections.

## Tests

```sh
python3 kernel/ports/arm64/tests/install/install_test.py kernel/ports/arm64/build/sdboot
python3 kernel/ports/arm64/tests/fatfm/native_test.py kernel/ports/arm64/build/sdboot
python3 kernel/ports/arm64/tests/boot/boot_test.py kernel/ports/arm64/build/sdboot/q9boot
```

The first test connects the real sender, receiver and FAT manager through host
pipes, with a simulated SD block transport and independent FAT-chain checks.
It covers success, bad CRC, truncated transport, invalid paths, disk errors and
replacement rollback. The ARM64 test covers the packaged file manager and IOMan
rename dispatch, including x28 preservation. Check the serial prompt after reboot on hardware.

## HDMI sound

Run `play` for a short test melody. See the [sound interface](../../../../../manager/sound/README.md) for WAV playback, stream formats and driver options.
