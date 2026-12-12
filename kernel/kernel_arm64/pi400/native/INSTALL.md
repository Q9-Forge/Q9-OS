# Updating SD files from running Q9

Leave the USB serial shell at its prompt and disconnect the Mac terminal
application to release the port. The Mac sender starts `usbinstall` on `/t0`
and sends the handshake. Run this from the repository root.

```sh
python3 kernel/kernel_arm64/pi400/native/install_tool.py kernel/kernel_arm64/build/sdboot
```

Protocol version 4 compares each destination on the Pi by size and CRC32 before
requesting its contents. Unchanged files are skipped without writes or backup
rotation. Both the Mac and Q9 show the file/module name and upload percentage. Q9
refreshes one line using carriage returns; each block acknowledgement carries
that progress text, so it cannot interfere with the transfer framing. Installation
is confirmed after readback and commit. If all files match, the installer returns
without rebooting. See below for older receivers.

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

## Updating a receiver without font or resize cursor support

If the receiver expects the old startup location or rejects a font or cursor path, first
install only the new `CMDS/usbinstall` with the current receiver and no
reboot. Start the updated receiver for the full install. The font must be
on the SD card before the new startup script runs.

## Upgrading from a single console

Older receivers may reject `startup` even if they speak protocol version 4.
For a first installation, mount the SD card on the Mac and back up any custom
startup script. Copy the staged `startup`, `CMDS`, `SCRIPTS`, `SYS`, `q9boot` and `q9pi400.img`
from `build/sdboot/rootfs/DD` to the corresponding paths on the boot partition.
Keep the final carriage return in `startup`. After boot, check for `t0`
in `mdir` and press Return in the serial terminal to check the second shell.

## Boundaries and failures

usbinstall is an ordinary user program using file and console paths; it does not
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
rename dispatch, including x28 preservation. Check the serial prompt after reboot on hardware.

## HDMI sound

Run `play` for a short test melody. See the [sound interface](../../../../manager/sound/README.md) for WAV playback, stream formats and driver options.
