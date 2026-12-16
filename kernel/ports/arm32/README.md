# Raspberry Pi Zero ARM32 kernel and WinMan

This port boots the Q9 parameter-block kernel on the original ARM1176 Pi Zero and Zero W.
It builds the Q9 core and parameter-block kernel from their shared source
lists. Run from the Q9-OS root with Arm GNU Toolchain installed.
The integration suite also uses QEMU and the mtools `mcopy` utility.
The build fetches TinyUSB at the revision in `driver/usb/bcm/tinyusb.rev`
once into `build/deps/tinyusb` (network needed the first time), as the
Pi 400 build does; set `Q9_TINYUSB_ROOT` to the absolute path of an existing
checkout at that revision to use it instead. The Pi 400 uses the same USB
device sources and revision. Set `Q9_TOOLS_ROOT` to the Q9-Tools checkout
if it is not next to Q9-OS. The monitor builds the same `window`, `display`
and `gplist` sources that ship with Q9.

```sh
sh kernel/ports/arm32/build.sh
python3 kernel/ports/arm32/test.py
```

The distribution is staged in `kernel/ports/arm32/build/rootfs/DD/`.
Its manifest is `build/rootfs/distribution.json` relative to this directory.
Copy the contents of DD to the root of a prepared Pi Zero FAT32 boot
partition. Preserve the firmware, device trees and config.txt. The firmware
loads `q9zero.img`. The Zero loader reads `q9boot` from the root of /dd.
The default build uses the root of the partition as /dd. To share a card
with the Pi 400, build a separate payload from the Q9-OS root with

```sh
Q9_DD_SUBDIR=ZERO Q9_ARM32_OUT=build/shared sh kernel/ports/arm32/build.sh
```

Copy the contents of `build/shared/rootfs/DD/` from this port to the
partition root. Only `q9zero.img` goes directly in the root. The complete
ARM32 bootfile is `ZERO/q9boot`. The Pi 400 keeps its own root `q9boot`.
FATFM uses ZERO as /dd, leaving the Pi 400 commands and startup untouched.
Keep the matching bootfile and directory together. The subdirectory
is a layout choice, not a security boundary.

At power-up the loader mounts FAT32 partition 1 and validates the complete
boot stream before jumping to the first module's entry point. The file starts
with `kernel.mod` and includes all startup modules. On a bad or missing
primary it tries `q9boot.old` in the same directory, then the embedded
recovery group. It ignores uncommitted staging files. The old modules-only
`q9boot.a32` is obsolete. Upgrade the loader and bootfile together.

The loader places the stream at 1 MiB. The CPU maps that section read-only
to programs and uses separate privileged memory for mutable kernel globals
and the stack. The kernel scans the stream in place and links the first
module to process 1. `system.elf` contains the kernel debug symbols and
`kernel.elf` is the firmware loader used by QEMU.

IOMan attaches /term
through SCF. The SD adapter exposes only the boot partition to FATFM
as /dd. The user process sysgo runs /dd/startup through q9sh, then opens
an interactive shell. The root startup procedure loads the shared GP
cursor files. Commands in /dd/CMDS and procedures in /dd/SCRIPTS run
through normal path and process services. Try the following at `q9$`.

```text
mdir
ident -m kernel
ident -q /dd/q9boot
mfree
procs
devs
dir /dd/scripts
wdev
wstack
```

Use Alt-F1 to return to the shell after a procedure raises another
window. A window showing redirected output has no shell of its own.
Run `q9sh <>>>/w2 &` for a second shell.

If the SD card or group is missing, incomplete or fails integrity checks,
the diagnostic monitor remains available at `zero>`. Boot with both boot slots
renamed to enter this recovery environment deliberately. The monitor
commands described below apply to this mode.

Both the ELF and raw binary must report a successful Q$Time call, the
worker argument and a passing kernel test. The raw loader places kernel.img
at physical address 0x8000. QEMU's default raw -kernel address differs.

The common kernel initializes its arena, process table, scheduler and service
tables. The BCM2835 system timer drives IRQs. A scheduled worker uses SVC to
read the clock and returns through the task exit stub. The idle task checks
that its arena space was reclaimed before starting the system or monitor.
The QEMU tests exercise UART updates, USB host enumeration through a hub,
mouse resizing, keyboard focus, hotplug and a fragmented FAT32 image.
The emulator test uses a temporary host-only ELF with DMA because QEMU
fixes the USB ID pin and models DWC2 host data transfers through DMA.
The hardware build selects its role at boot and uses FIFO transfers.

## Hardware setup

Connect HDMI before firmware boot. Use a Pi Zero FAT boot partition with matching Raspberry Pi firmware,
including bootcode.bin, start.elf, fixup.dat and the board device tree.
For a monitor-only card, copy just `build/kernel.img` as `q9zero.img`. Use these settings on an original
Pi Zero or Zero W boot card.

```ini
kernel=q9zero.img
kernel_address=0x8000
arm_64bit=0
auto_initramfs=0
enable_uart=1
init_uart_clock=48000000
[pi0w]
dtoverlay=disable-bt
[all]
```

On a wireless Zero include the matching overlays/disable-bt.dtbo file.
The PL011 console uses GPIO14/15 at 115200 8N1. Connect the USB data
port to a host to use the same monitor over USB CDC. Opening the port
with DTR asserted prints a fresh prompt. Use `help`, `status` or `echo TEXT`.
On macOS run `python3 kernel/ports/arm32/test_usb.py` with other terminals
closed to test the echo and verify that the Q9 tick count advances.

For a local keyboard and mouse, install the current image on SD first.
Power the Zero through PWR IN and connect a micro-USB OTG adapter with a
hub and USB boot-protocol keyboard and mouse to USB before power-up.
The USB host handles controller events on BCM2835 IRQ 9. TinyUSB runs
enumeration and HID callbacks outside interrupt context. At SD startup
look for `USB host port` with the port register and interrupt count, then
`USB hubs` with hub, device, keyboard and mouse counts at /term startup.
The Zero negotiates full speed for HID through a hub. Enumeration continues
at the shell. In the recovery monitor, use `status` for a fresh count.
Use `window /w1 mouse` to see coordinates, buttons and the target window.
Try `wstack`, drag a title bar, then resize from an edge or corner.
Ctrl-Left/Right cycles focus. Alt-F1 through Alt-F4 select windows.
Alt-G tiles them. To use the Mac updater again, boot with the Mac data
cable attached instead of the OTG adapter. The roles are mutually exclusive.

After the kernel test passes, ACT repeats a six-second cycle. Count the
long flashes first, then the short ones. A steady half-second toggle
indicates a kernel stop. In host mode, one short pulse means waiting for
HID and five means at least one interface has mounted. The table describes CDC.

| Short flashes | One long flash (startup failed) | Two long flashes (controller running) |
| --- | --- | --- |
| 1 | Mailbox busy | Waiting for a USB bus reset |
| 2 | No firmware reply on either GPU alias | Reset or enumeration detected |
| 3 | Invalid power response | Host requested setup or descriptors |
| 4 | USB power unavailable | Host configured the device |
| 5 | Unexpected controller ID | Terminal asserted DTR |
| 6 | Driver initialization failed | Driver status unavailable |
| 7 | Received only unrelated mailbox replies | — |

## Diagnostic monitor windows

The shared boot directory supplies `vidpi` and `winman` as ARM32 PIC driver
modules. The monitor uploads the original `console.fnt` GP records from the
RAM image. The default display is 80×24 on a 1024×768 framebuffer. The
Pi 400 and Zero both use `driver/video/bcm` and the common span renderer.

Type `windows` at the USB or UART prompt for the list of available procedures.
These examples use the distribution's files from `tools/image/common/windows`.

| Command | Result |
| --- | --- |
| `wcheck` | Four windows showing attributes, overlays, block copies and graphics |
| `wgrid` or `wstack` | Four tiled or overlapping windows |
| `window /w2 select` | Raise the second window and route monitor input to it |
| `window /w4 76 1 48 18` | Move and resize the fourth window, clearing its contents |
| `window /w24 mosaic` | Six columns by four rows |
| `echo Hello <>/w2` | Write to another window |
| `wplot` | Full-screen indexed graphics with text |
| `w40`, `w80`, `w128` | Restore text at 40×24, 80×24 or 128×48 |
| `gplist` | Inspect allocated GP buffers |

Ctrl-N and Ctrl-P switch windows. Terminals that send the standard Ctrl-Right
and Ctrl-Left sequences also work. Press Escape followed by 1–4 to select
directly, G for the grid or Enter to zoom. Each window retains a partly typed
line until the serial connection closes. In graphics mode the prompt remains
on serial to avoid painting over the canvas. The CDC connection and the local keyboard
both feed the same monitor and WinMan shortcuts.

Run `python3 kernel/ports/arm32/test_usb.py --windows` with the port free to
exercise the layouts and verify the arena and GP allocations on hardware.
This changes the display and finishes in 80×24 text mode. The QEMU test
uses the same sequence over the emulated UART.

## Read-only SD diagnostics

`sdinfo` binds the PIC `sdpi` driver on demand. It checks two reads of
the MBR, lists partition bounds and uses the shared boot adapter to mount
FAT32 partition 1. It reports the size and CRC32 of `/q9zero.img` on the
card, which may differ from the running USB image. The monitor never
executes that file. The boot reader uses read-only FatFs. After startup FATFM can read and
write within the validated partition through the same sdpi instance.
Set `Q9_SD_READ_ONLY=1` when building for write-protected operation. Run `python3 kernel/ports/arm32/test_usb.py --sd --windows` on a
Mac to check repeatable reads, then exercise the window scripts.

## Position-independent system modules

Run `pic` at the monitor. The shared kernel scans an embedded boot range
and links `picprobe` from the module directory. The test runs it at two
addresses with three private data areas. It checks independent counters,
initialized data, zero-fill, function and constant pointers, unchanged
code, and arena reclamation. The build also leaves `build/picprobe.mod`
as a standalone module.

The ARM-state C entry point is `mod_entry(statics, globals)` in
`.text.entry`. The kernel saves the caller's r9 and sets it to the
instance's global offset table. Build with the PIC flags in `build.sh`,
`module.ld` and retained ELF relocations. The host packer uses the shared
Q9 header, idata, idref and CRC-24 encoder. The linker's private address
0x10000000 only distinguishes data from text during packaging.

## USB RAM updates

Install an image with the `update` monitor command on SD once. Close other
serial terminals and run the following from the Q9-OS root on the Mac.

```sh
sh kernel/ports/arm32/build.sh
python3 tools/image/update_tool.py send kernel/ports/arm32/build/q9zero.q9u
```

The shared Pi sender selects the Q9ZERO serial number, checks the monitor
banner and issues `update`. The Zero uses board ID 0 in the Pi 400's
Q9PIUPD1 protocol. The receiver checks the target, length, addresses,
entry instruction and CRC before accepting the sender's boot confirmation.
Only send trusted images. The checksum detects corruption and provides no
authentication.

The Zero reserves 63–64 MiB for staging and the copy routine. The new
image loads at 0x8000. USB disconnects and reappears during the restart.
After reconnecting, run `python3 kernel/ports/arm32/test_usb.py` to verify
the monitor and timer. Power cycling restores the SD version.

The raw QEMU test runs the sender over the emulated UART, including wrong
board, bad CRC, cancelled boot and a full restart of the transferred image.

## Scope

The ARM1176 identity map caches the kernel and the 2–63 MiB arena. The
update area, mailbox buffers and GPU framebuffer stay uncached. A RAM boot
drains and disables caches before overwriting the running image.

ARM-state programs run in USR mode. Kernel services run in SYS mode.
The MMU protects low kernel memory and hardware registers from direct
user access. The arena is shared and there is no per-process memory
isolation. Run only trusted software. The CPU sync value is provisional.
The base distribution omits games, sound and networking. The sibling
Q9-Games project builds the optional game files with `python3 zero.py`. USB RAM updates require the
diagnostic monitor. The emulator tests do not cover physical USB timing.
