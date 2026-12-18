# Pure Q9 x86 Image (`tools/image/x86/`)

Builds and boots a 100% Q9-native 32-bit x86 system image with a Q9Boot module stream at `/dd/q9boot` on the RBF IDE disk. QEMU's Multiboot loader reads that stream and loads its kernel module.

## Components (the kernel-first Q9 module stream is `/dd/q9boot`)

| Component | Source | Role |
|---|---|---|
| `kernel` | `kernel/ports/x86/kernel.mod`, first in `q9boot` | File-backed image validated and loaded at 1 MiB; BSS is reserved separately and zeroed at entry |
| `platform` | `kernel/ports/x86/platform.S` | x86 PIC/PIT platform operations, loaded and bound as a Q9 system module |
| `/dd/q9boot` | `kernel.mod` + the 16 IDE boot modules | Unpadded, kernel-first concatenation of Q9 modules, matching the other ports' bootfile format |
| `q9boot.elf` | `kernel/ports/x86/q9boot/` | QEMU Multiboot loader; receives the `/dd/q9boot` stream from the launcher, validates its modules, prepares free RAM ranges, and enters the kernel |
| `q9kernel.elf` | `kernel/ports/x86/` (`release`) | Linked kernel image used to produce the flat `kernel` Q9 module |
| `init` | `tools/image/common/init.S` | System configuration (`ioman`, `/term`, `/dd`, `sysgo`) |
| `ioman` | `ioman/paramblock/` + `kernel/ports/x86/ioman_entry.S` | Shared I/O manager core with x86 entry code |
| `scf`, `sc16550`, `nuldrv` | `manager/scf/scf_common/` + `tools/image/x86/build_manager.sh`, `driver/scf/` | SCF file manager + COM1 16550 UART + null driver |
| `pipeman` | `manager/pipe/pipe_common/` + `tools/image/x86/build_manager.sh` | Pipe file manager (`/pipe` anonymous & named FIFOs) |
| `rbf32` (module `rbf`), `rbata` | `manager/rbf/rbf_common/` + `tools/image/x86/build_manager.sh`, `driver/block/ata/` | RBF file manager + IDE/ATA PIO LBA28 block driver |
| `term`, `w`, `null`, `pipe`, `h0` | `tools/image/common/desc_*.S` | Device descriptors (`/term`, `/w`, `/null`, `/pipe`, `/h0`) |
| `sysgo`, `login`, `tsmon`, `q9sh` | [cmds/](../../../cmds/README.md) + `lib/q9rt/x86/` | Shared startup/session programs and interactive shell |
| `echo`, `mdir`, `mfree`, `procs` | `Q9-Tools/SYSTEM/` | Core system utilities, linked with the shared Q9 runtime |
| `dir`, `list`, `copy`, `del`, `makdir` | `Q9-Tools/SYSTEM/` | RBF file & directory utilities, linked with the shared Q9 runtime |
| `disk.img` (`/dd/q9boot`, `/dd/CMDS/`, `/dd/SYS/`) | `tools/image/x86/mk_rbf_disk.py` | 2 MiB Q9 RBF IDE disk image with the boot module stream at its root |

All x86 modules are compiled with `clang --target=i386-unknown-none-elf -fpie -fvisibility=hidden -fno-jump-tables` and verified to contain **zero absolute relocations and zero GOT entries**.

## Usage

```sh
# Build image (q9boot, q9boot.elf, bootfile, disk.img, bootfile.manifest)
sh tools/image/x86/mk_x86_image.sh /tmp/q9x86-image

# Boot interactively in QEMU with IDE RBF disk (exit QEMU with Ctrl-A X)
sh tools/image/x86/run_x86_qemu.sh /tmp/q9x86-image

# Run automated QEMU smoke test (42 checks, with timeout)
sh tools/image/x86/test_x86_image.sh
```

## Legacy BIOS USB boot with a RAM disk

From the Q9-OS root, build the image and boot it with three memory sizes in QEMU.

```sh
out=tools/image/x86/build/optiplex
Q9X_USB_BOOT=1 sh tools/image/x86/mk_x86_image.sh "$out"
python3 tools/image/x86/test_usb.py "$out/q9-usb.img"
```

The 8 MiB raw image goes on a dedicated USB stick as a whole-disk image.
Writing it replaces the target partition table. On the OptiPlex 9010,
choose the legacy USB storage entry from the F12 boot menu. This image
requires a BIOS with extended disk reads, E820 and block move support.
The local /term shell starts in WINMAN at 80 columns and 24 rows. The BIOS
bootstrap looks for a 1024x768 VBE linear framebuffer with 32-bit XRGB
pixels. If the mode is unavailable, it keeps VGA text mode 3 (80x25, single console). Set
`Q9X_VGA_TEXT=1` when building to force text mode for that boot bank.
The manifest requests graphics with `QFB1` at offset 976. Older banks
remain in text mode. Switching banks via COM1 also switches this request.

The PC bootstrap checks the pitch, channel layout and physical range
against the E820 RAM map. It passes the framebuffer to scpc at 0x5000.
The bootfile contains separate `scpc` and `winman` modules. On the first
graphics open, `scpc` links the shared WINMAN driver and creates a private
instance for the physical display. The last close releases the instance
and driver link.

The focused text cursor changes phase every 500 ms. Typing restarts its
visible phase. Each window keeps its own interval and glyph. See the
[shared WINMAN display codes](../../../kernel/ports/arm64/pi400/native/WINDOWS.md)
for steady mode, speed and visibility. The VGA text fallback uses the hardware
cursor.

The USB image uses `/dd/startup`. Like the Pi 400 it loads the three
console font sizes from a file before printing the welcome message.

```sh
merge /dd/SYS/FONTS/console.fnt >/term
```

The file contains only GP load records. The VGA fallback consumes these
records without displaying them and keeps its hardware font. IOMan
shares one SCF driver instance per port.
Each numbered descriptor uses a distinct logical unit. The USB smoke
test reads actual QEMU pixels to check glyphs, input routing, stacking
order and exact restoration of /term after the other paths close.
The PC console accepts a legacy set-1 keyboard and boot-protocol USB HID
keyboards and mice. The `usbpc` module binds the first accessible xHCI
controller on PCI bus zero to the shared Q9 USB host. It requires an
assigned memory BAR below 4 GiB and a working TSC and PIT channel 2.
On the OptiPlex 9010's Intel 8086:1e31 controller, Q9 requests the USB 2
companion ports allowed by the chipset routing mask. The COM1 boot log
lists USB controllers. Ports wired exclusively to EHCI lack native HID support.

The graphical console loads the pointer and resize sprites from
`/dd/SYS/CURSORS`. Run `window /w1 mouse` to see the current coordinates,
buttons, wheel and window. Run `wstack` on a full installation to try dragging
by the title bar or resizing from a window edge. The top four pixels of the
title bar resize the window. The VGA text fallback keeps keyboard input.

After building the USB image and distribution, run
`python3 tools/image/x86/test_mouse.py "$out"` for the end-to-end QEMU test.
It uses a disposable SATA image and a read-only USB image.

### Sound

Run `volume` to check the master level. Use `volume 0` to mute all games
and `volume 25` to restore the boot default.

Run `play -l` to discover outputs on `/snd`. Use `play -o hdmi`,
`play -o phones`, `play -o speaker` or `play -o lineout` to select one.
See the [sound interface](../../../manager/sound/README.md) for routing
and stream status codes. Run `play` for four rising notes, or `play /dd/music/song.wav` for signed
16-bit mono or stereo PCM at 8–48 kHz. Run `play &` followed by `play` to
exercise two streams. The shared sound manager and mixer feed `sndhda`
through `/snd`. Hardware starts on the first open and stops on last close.
The PC build scans PCI buses for HD Audio controllers and needs a
firmware-assigned memory BAR below 4 GiB. HDMI needs an active display
link. The driver supports short-form connections to stereo converters.
On the OptiPlex 9010 the Realtek ALC269VB handles the analog jacks
and speaker. The Radeon adapter has its own HDA controller. An `hdmi`
entry without `connected` means the codec advertises a display output
without detecting a live audio sink. Q9 does not program the Radeon
display engine to bring up an audio link.

Run `python3 tools/image/x86/test_sound.py "$out"` after building the
distribution. It checks recorded PCM from QEMU's analog HDA codec,
including pitch, stereo channels, reopening the device and mixing.

The startup script runs a second shell on /t0 (COM1 at 115200 8N1,
flow control disabled). The kernel boot diagnostics remain on COM1.

The BIOS loads the 16 KiB bootstrap and reads the rest from the same drive.
The bootstrap places Q9Boot at 2 MiB, the 2 MiB RBF disk at 0x210000 and
the recovery module stream at 0x410000. The BIOS stage collects up to 256 E820 entries.
It merges adjacent usable regions and excludes firmware reservations,
nonvolatile memory and holes, even if records overlap or arrive out of
order. The 32-bit handoff carries up to 64 usable ranges from 1 MiB to
0xfffff000 (exclusive). RAM mapped above 4 GiB is unavailable. A contiguous
region from 1 to 16 MiB is required for startup. Q9Boot reserves memory
through the end of the stream. The RAM disk driver exposes the intervening disk
as `/r0`. SYSGo aliases `/dd` to `/r0` during recovery. Changes to the RAM disk disappear on reboot.
The USB bootfile omits the ATA driver. No SATA mode changes are needed.
The PC platform reports PCI storage controllers on bus zero over COM1
without opening any disks. The separate IDE image uses `rbata` for
legacy ports and 512-byte logical sectors. It issues IDENTIFY before
transfers and bounds each request by the disk capacity and LBA28.
An AHCI controller needs a different transport.

The smoke test attaches only a read-only USB disk to SeaBIOS and checks
startup, local keyboard editing, scrolling, the serial shell, module
listing, free memory, RBF writes and RTC persistence with 64 MiB, 512 MiB
and 4 GiB of installed RAM. Use `mfree -e` to inspect the free regions.

Run the synthetic firmware map tests from the repository root.

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror tools/image/x86/e820.c \
    tools/image/x86/test_e820.c -o /tmp/q9-test-e820
/tmp/q9-test-e820
```

### Overlapping consoles

In graphics mode, start three more shells from /term or /t0.

```
q9sh <>>>/w2 &
q9sh <>>>/w3 &
q9sh <>>>/w4 &
```

The desktop switches to a 128x48 grid. Opening a path leaves keyboard
focus with the current shell. Use Ctrl+Right or Ctrl+Left to cycle and
raise windows, or Alt+F1 through Alt+F4 to select /term through /w4.
Alt+G tiles the windows, Alt+S cascades them, and Alt+Enter toggles
full screen. Alt+4, Alt+8 and Alt+1 select 40x24, 80x24 and 128x48.
Input currently uses the keyboard only. COM1 remains independent.

Type `exit` in an extra shell to close it. A window lasts until its last
path closes. For example, `mdir -u >/w2` is transient unless another
process already has /w2 open. The startup file opens only /term and /t0.

### Updating the USB stick over COM1

Flash an installer-capable image once. For subsequent builds, leave the
stick in the PC. Close other serial clients and start this command on the
host before rebooting into the legacy USB entry.

```sh
out=tools/image/x86/build/optiplex
Q9X_USB_BOOT=1 sh tools/image/x86/mk_x86_image.sh "$out"
python3 tools/image/x86/serial_install.py --port /dev/cu.usbserial-12 "$out/q9-usb.img"
```

Select the port connected to COM1. The BIOS stage checks for a host for
about two seconds. With no response, normal Q9 startup continues. The
host waits for the installer banner before transmitting anything. It
reports completion after the new serial shell starts. Use a trusted
physical serial connection. CRC32 detects corruption but does not
authenticate a sender. The serial installer replaces the loader payload,
RAM disk template and kernel/module stream. Bootstrap or protocol changes
require a new physical flash. Save any runtime files you need before reboot.

Two boot banks occupy fixed areas of the 8 MiB image. Their two-sector
manifests start at LBA 32 and 40. Data starts at LBA 64 and 8192.
The bootloader bounds each bank to 240 blocks of 16 KiB, verifies the
newest valid bank, and falls back to the other if necessary. A serial
update reuses matching blocks from either bank, requests missing blocks,
reads back each write and commits the inactive manifest last. Only the
BIOS boot device is used. To roll back, send a previous compatible build.

Run the transfer tests against a disposable copy in QEMU.

```sh
python3 tools/image/x86/test_serial_install.py "$out/q9-usb.img"
```

### Restarting from the serial console

Run `reboot` without arguments from either shell as user 0.0. The PC
resets immediately and loses all RAM disk changes. The BIOS boot order
still applies. Use F12 to select legacy USB if the default is Ubuntu.

To restart and then install in one operation, start with an idle COM1
shell and run the following on the host.

```sh
python3 tools/image/x86/serial_install.py --port /dev/cu.usbserial-12 --reboot "$out/q9-usb.img"
```

The host verifies the shell with `ver` before sending `reboot`. Omit
`--reboot` to wait for a manual restart instead.

The installer compares 16 KiB blocks by position and CRC. It can reuse
a match from either USB bank. At 115200 baud with 8N1 framing a transmitted
block takes at least 1.42 seconds. BIOS startup and verification add time.

The USB builder keeps the following regions in the 2 MiB RBF image.
Block numbers in this table start at the beginning of the disk image.

| Blocks | Contents |
|---|---|
| 0–3 | Directories, allocation map, file descriptors and small startup files |
| 4–11 | Console font family |
| 12–31 | Disk copy of Q9Boot |
| 32–95 | One block per command in build order |
| 96–127 | Larger commands and additional commands |

Unused sectors stay free for runtime writes. Append commands to preserve
existing positions. Moving a command across the 16 KiB threshold or changing
the size of a larger command can move other files in the overflow region.
The separate kernel-first boot stream can also change independently.

Run `python3 tools/image/x86/test_usb_layout.py` to compare changed blocks
for compact and aligned images. Run `python3 tools/image/x86/test_serial_install.py "$out/q9-usb.img"`
for update, interrupt, corruption and rollback checks on a temporary image.

### Real-time clock

The x86 init module selects [rtcpc](../../../driver/rtc/pc_x86/README.md).
Use `date` to read UTC. As user 0.0, `setime YY MM DD hh mm ss` changes
the system and hardware clocks. The time persists across a reboot even
though files on the RAM disk do not.

### Read-only SATA inspection

Boot the USB image and run `diskinfo`. The PC binding provides `/hd0` through
`/hd5` by controller port. Absent drives are skipped. The command reports
MBR entries, verifies the checksums of primary and secondary GPT headers and
entry arrays, and lists sector ranges, names and sizes in whole MiB. It
recognizes standard 128-byte GPT entries and can report ext filesystem block
counts. These checks do not replace filesystem checks. The boot volume remains
the RAM disk. See the [shared driver](../../../driver/block/ahci/README.md).

Test with disposable SATA disks in QEMU.

```sh
python3 tools/image/x86/test_ahci.py tools/image/x86/build/optiplex/q9-usb.img
```

### Persistent Q9 volume

The USB build binds `/h0` to FATFM and the dedicated Q9 GPT partition on
SATA port zero. The [driver](../../../driver/block/ahci/README.md) validates
both partition tables before permitting volume access. Raw `/hd0` stays
read-only. USB boot and the recovery disk at `/r0` are independent of the volume.

Run `diskinfo` and `q9format` without arguments to inspect the layout and
unique partition ID. For initial setup only, `q9format <partition-uuid>`
writes FAT32 metadata and can destroy existing data in that partition.
Check the ID against the intended empty partition first. There is no automatic
formatting or repartitioning. Check persistence with `dir /h0`,
`echo hello >/h0/test` and `list /h0/test` after a reboot.

Run `python3 tools/image/x86/test_q9_volume.py tools/image/x86/build/optiplex/q9-usb.img`
to test formatting, reboot persistence, invalid GPT layouts and adjacent data
on a sparse disposable disk.

### Optional legacy BIOS boot from an internal SATA disk

Once the distribution boots from a marked Q9 FAT32 volume, the BIOS can
load Q9Boot and its recovery disk from the same drive. This requires
legacy BIOS disk reads, a blank protective MBR code area, a 512-byte
sector GPT disk below 2 TiB and a BIOS willing to boot that disk.
UEFI boot entries remain separate. On the OptiPlex 9010, use F2 →
General → Boot Sequence, select Legacy, check the internal drive and
move it to the top. F12 can boot a drive even when it is unchecked in
the automatic boot sequence.

Run `python3 tools/image/x86/test_internal_boot.py "$out"` to exercise
a disposable GPT disk with no USB device on its second boot.

1. Run `python3 tools/image/x86/internal_boot.py "$out/q9-usb.img" files`
   using the matching USB build. Sync the new directory to the Q9 volume
   once with `ddsync.py pc files --port "$port"`.
2. With the filesystem offline, use
   `python3 tools/image/x86/internal_boot.py "$out/q9-usb.img" plan --disk disk.raw --guid "$guid"`
   on a whole-disk raw image. Use the Q9 partition's unique GUID.
   The tool verifies both GPT copies, checks FAT chains and file hashes,
   and saves original.mbr and internal.mbr without writing to the disk.
3. The plan applies only to that precise disk layout and file allocation.
   Back up both GPT copies and sector zero, verify the original sector and
   file locations again, and install only bytes 0–439 of internal.mbr.
   Verify the full sector and both GPT copies afterward. To undo the
   install, restore only the original 440 bytes after checking disk identity.

Keep `/h0/q9bios.sys` and `/h0/q9ram.sys` in place. The MBR records their
sector locations. Moving, replacing or defragmenting them requires a new
plan after restoring the original boot code. Normal compatible updates to
`/h0/q9boot` still work. Refresh the bootstrap files and plan when changing
the required module inventory or loader ABI. Keep a bootable USB stick for
recovery and USB bank updates. The internal bootstrap only reads sectors
and prints `Q9BIOS: internal disk` on COM1. The shared loader's fallback
message still says `USB recovery stream` even for an internal recovery copy.

### Installing the PC distribution

For a USB bootstrap, keep the stick in the PC. The BIOS loads Q9Boot, a recovery
disk and a fallback kernel and module stream from it. Before kernel entry,
the loader uses the same PC AHCI transport and GPT checks as rbahci and a
read-only build of FatFs. On a marked Q9 volume it reads `/h0/q9boot`
into separate RAM, checks module sizes, header parity and CRC24, and
matches the module names, types and order against the USB boot set. A
missing, incomplete or invalid stream makes the loader try `/h0/q9boot.old`
with the same checks. If both fail, it uses USB recovery. COM1 names the
selected source as `Q9Boot: SATA /h0/q9boot`, `Q9Boot: SATA /h0/q9boot.old`
or `Q9Boot: USB recovery stream`. The loader never boots `q9boot.new`.
These integrity checks assume trusted boot media. The stream limit is
1 MiB and the kernel must fit the linked memory span of the USB build.

Use `python3 tools/image/x86/test_sata_boot.py "$out"` with a USB build
to test a distinct SATA kernel and fallback on a disposable GPT disk.
When changing the boot module set, update the USB image as well as the
distribution. A valid SATA file takes precedence over the USB stream.

For the first upgrade from the old device names, install the USB bank
before syncing the full distribution. The renamed descriptors change the
boot inventory, so the loader uses the USB recovery stream until the new
SATA bootfile is in place. The partition ID, FAT filesystem and filenames
stay the same. At the COM1 shell use `chx /r0/CMDS` to select the updated
receiver for that session. Run the full PC sync with `--reboot` and check
for `Q9Boot: SATA /h0/q9boot`. No formatting is required.

SYSGo selects the system directory independently. On a completed
installation it uses an IOMan alias to direct
`/dd` to `/h0`. The physical directory shown by `pwd` is `/h0`. The shell
loads programs from `/dd/CMDS` and searches `/dd/SCRIPTS` for procedures.

The PC and Pi distributions use `Q9-Games/wildbits.py` to read the same nine
themes from a pinned NitrOS-9 revision. Set `NITROS9_ROOT` if the checkout is
outside the default location. Run `countchocula` in a graphical window, then
`display 0c` to clear the window with the new background. The scripts live in
`/dd/SCRIPTS`.

The graphical boot set includes `w` and `w2` through `w7`. Opening `/w`
selects the first free numbered device up to `w24`. Try `wwild`, or hold
`w2` through `w7` with `iniz w2 w3 w4 w5 w6 w7`, then run `iniz w`.
The resulting `w8` descriptor remains in `mdir` after `deiniz w8`.
Direct access to `/w8` before allocation returns error 221. The serial IDE
image contains the selector and returns 221 when its driver is absent.

Run `allgames` once from a fresh graphical session. The launcher uses
`/w` for additional windows and starts each staged
AGI or Z-machine game in its own window. The 5 by 4 overview holds up to
18 games, the shell and a controls window. Click a game and press Alt-Enter
to zoom. Use Ctrl-Left or Ctrl-Right to switch games, Alt-S to overlap
windows, Alt-M to restore the overview and Alt-F1 to select the shell.
The `gamestack` procedure cascades the windows and selects the last game.
Mosaic locks the grid. In cascade mode, drag the title bar to move a window
or drag an edge or corner to resize it.

Start with the USB build above and a formatted Q9 volume. Use sibling Q9-Tools
and Q9-Games checkouts. Stage game data with the existing Q9-Games packaging
tools first. The [shared distribution manifest](../common/distribution.py)
uses the game selection in `Q9-Games/build/stories.json` and `agi.json`.
For an older build without `agi.json`, it selects recognized AGI packages
already present. Rebuild the stage after changing the selection. The host
uses `distribution.json` beside `dist` to skip unrelated staging files.
The PC build links to the selected `.agi` and `.z3` files under
`Q9-Games/build/DD/GAMES` and builds both interpreters for i386. No game
resources belong in the OS source tree. Keep private packages local.

```sh
x=tools/image/x86
out="$PWD/$x/build/optiplex"
Q9X_USB_BOOT=1 sh "$x/mk_x86_image.sh" "$out"
python3 "$x/build_dist.py" "$out"
python3 "$x/test_distribution.py" "$out"
```

The test uses a temporary disk and the Bayou, Department, Beacon and Raaka-Tu
packages. For hardware, install the matching USB image first. With an idle
administrator shell on COM1, run the following from the host.

```sh
python3 tools/image/ddsync.py pc "$out/dist" --port /dev/cu.usbserial-12 --reboot
```

The same [host command](../ddsync.py) and Q9-Tools `ddsync` receiver also
support [Pi 400 SD updates](../../../kernel/ports/arm64/pi400/native/INSTALL.md).
COM1 carries raw Q9SYNC1 frames. The Pi wraps the frames in printable lines.
The BIOS recovery installer runs before Q9 and uses its own block protocol.

The shared `reboot` command requires the privileged power service and x86
platform ABI 2. Only group 0, user 0 can request a reset. When upgrading
from the assembly command, update the matching USB bank first. Use
`ddsync.py pc` with a directory containing only the new `q9boot` and
`--reboot` so the existing command restarts the old kernel. Confirm the
SATA boot before syncing the full distribution. An older recovery kernel
may require a physical restart if paired with the new command.

Before sending a distribution with `q9boot`, the host checks its module
headers, parity and CRCs. It uses `ident -q /r0/q9boot` on the target to
compare the USB recovery bank's module names, types, languages and order.
New editions and sizes are allowed. If the inventories differ, install
the matching USB bank with `serial_install.py --reboot` and retry.
For a partial update with `--reboot`, the host checks the installed
`/h0/q9boot` when the source omits it. After reset, the updater verifies
the SATA loader message. The shell can report `/h0` even on USB recovery.

The receiver compares length and CRC32, reuses matching bytes from `/r0`,
and verifies changed files after closing them. The optional host LZ4 library
compresses serial payloads. Each file must be at most 2 MiB. Keep backups
of edits to managed files, including `startup`. Ordinary files are replaced
in place. The first install writes `SYS/q9ready` last.

### Bootfile recovery

Updates containing `q9boot` use `/r0/CMDS/ddsync` from the USB bank.
Install an updated USB bank first. If an old disk receiver answers, a
full distribution upgrades just that command after matching it to the USB
bank. The host then checks slot support again before sending the bootfile. The receiver validates the incoming
kernel and modules against the USB inventory, writes `q9boot.new`, closes
and verifies it, then moves a valid primary to `q9boot.old` before promoting
the staged file. An unchanged primary leaves the backup alone. Repairs of a
missing or invalid primary preserve the existing backup.

If the loader reports `q9boot.old`, retry with a complete verified bootfile.
The updater reports backup boot separately from a successful primary boot.
FAT32 metadata writes and the whole distribution are not transactional.
The fallback covers failures detected before kernel entry. A later kernel
crash or missing command does not trigger an automatic retry.

A missing volume, invalid marker, missing startup or receiver, or failure to
load the shell leaves `/dd` on the recovery disk. To force recovery, build the
USB image with both `Q9X_USB_BOOT=1` and `Q9X_RECOVERY_ONLY=1`. Keep the
serial shell command in a custom `/dd/startup` if COM1 access is needed.

On the PC console try `games`, `wgrid`, `wstack`, `wdraw`, `gplist`,
`agi bayou` or `zmachine beacon`. Alt-F1 through Alt-F4 select windows.
Ctrl-Left and Ctrl-Right cycle through them. After a layout demo, use
`deiniz w2 w3 w4` and `w80` to restore the primary console.

### Optional Ethernet and SSH developer image

For a RAM-rooted trial, set the two wolf paths to existing local checkouts
matching the revisions in tools/q9build/wolf.py. No dependency is fetched.

```sh
export Q9_WOLFSSL=/path/to/wolfssl Q9_WOLFSSH=/path/to/wolfssh
out=/tmp/q9-x86-ssh
Q9X_USB_BOOT=1 Q9X_RECOVERY_ONLY=1 Q9X_ETHERNET=1 Q9X_SSH=1 \
    sh tools/image/x86/mk_x86_image.sh "$out"
python3 tools/image/x86/test_ethernet.py "$out/q9-usb.img"
python3 tools/image/x86/test_ssh.py "$out"
```

The Ethernet option adds the Intel driver, shared netip and socket modules,
ping, ifconfig, netstat, host and HTTP-only wget. The SSH option adds the
shared pseudo-terminals, the pcrng SCF driver, /rng and the q9ssh, ssh and
scp commands. The boot report identifies the CPU and reports long mode,
RDRAND and SMBIOS capacity when available. Q9 still uses the 32-bit RAM map.
The entropy driver checks CPUID and rejects unavailable entropy.

The image contains no SSH keys or startup listener. The test generates
disposable keys and checks shell, direct command and file download over a
loopback-only QEMU forwarding rule. It also checks rejection without RDRAND.
On an enrolled test system, run q9ssh locally once per connection. Use SSH
exec for a single command. Interactive clients should wait for the shell
prompt before sending input and keep stdin open until the shell exits.
Never publish enrolled USB banks or use them as public release inputs.

The existing internal loader checks the ordered boot module list. Changing
that list needs a matching recovery stream. Copying q9boot alone can leave
the machine running its old recovery build.

### Keeping the base PC boot inventory on SATA

For an existing installation whose internal recovery stream has the base
PC module list, build in a fresh output directory with SATA enabled. Keep
the RAM-only image above for recovery. Use the same pinned wolf paths.

```sh
sata=/tmp/q9-x86-sata
Q9X_USB_BOOT=1 Q9X_RECOVERY_ONLY=0 Q9X_ETHERNET=1 Q9X_SSH=1 \
    sh tools/image/x86/mk_x86_image.sh "$sata"
python3 tools/image/x86/test_ssh.py "$sata" --modules
python3 tools/image/x86/stage_network.py "$sata" /tmp/q9-network-tree > /tmp/q9-network-start
```

The staging tool writes a new tree containing the base q9boot, CMDS and
MODULES. Its standard output contains CR-terminated startup records. Merge
these before the shell launch in the root startup file. They load the
modules and run netstart as system owner. Only add `q9ssh daemon >/null &` after
enrolling a host identity and authorized public key. Startup can finish
before DHCP completes. Allow time for the listener to become available.

Compare the staged boot inventory with the existing internal recovery
inventory before installation. Preserve the current bootfile and startup.
Do not replace q9bios.sys, q9ram.sys or the MBR for a compatible upgrade.
The staging tool never writes to the target or copies private keys.

On an enrolled Dell, use the Mac interface connected to its LAN, for example

```sh
python3 tools/image/q9ssh.py --identity ~/.ssh/q9-dell --discover en0 --check
python3 tools/image/q9ssh.py --identity ~/.ssh/q9-dell --discover en0 --exec ping
```
