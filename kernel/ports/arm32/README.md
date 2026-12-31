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
Its manifest is `build/rootfs/distribution.json` relative to the port directory.
With the ARM32 Wallpaper tool in the Q9-Tools catalog, the image runs the
shared `/dd/SCRIPTS/wdesktop` at startup. It opens two shell windows with
`/dd/IMAGES/bayou-night.jpg` as the desktop background.
Set `Q9_ZERO_SSH=1` and the pinned `Q9_WOLFSSL` and `Q9_WOLFSSH` checkout
paths to include the shared SSH commands and entropy modules in this same
manifest. Network enrollment, SSH keys and daemon startup remain deployment
configuration.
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

### Networking outside q9boot

The ARM32 base bootfile includes the service binding and startup hook.
After IOMAN registers the file calls and opens the system paths, the
kernel loads optional network files through the Q9 file loader before it
forks sysgo. IOMAN has no networking-specific logic.

| Q9 file | Role |
| --- | --- |
| `/dd/MODULES/wifipi` | Pi Zero W SDIO radio driver |
| `/dd/MODULES/netip` | Shared IPv4, ARP, DHCP, ICMP, UDP, TCP and DNS |
| `/dd/MODULES/sockman` | Socket file manager |
| `/dd/MODULES/sock` | Driverless socket path descriptor |
| `/dd/CMDS/ifconfig` | Interface address, flags and effective MTU |
| `/dd/CMDS/netstat` | IPv4 routes and network statistics (`-s`) |
| `/dd/CMDS/tcpecho` | Serial-paired TCP echo test |
| `/dd/CMDS/ping` | Gateway, hostname or IPv4 echo |
| `/dd/CMDS/sntp` | Set UTC once or enable background sync at boot |
| `/dd/CMDS/wget` | HTTP and optional HTTPS to a new file or standard output |
| `/dd/CMDS/netcheck` | Shell command for test transfers |
| `/dd/CMDS/netget` | Install one pinned networking module |

Use trusted SD media. The loader checks module identity, type, header and
CRC before registration. These checks detect corruption and provide no
authentication. A missing or invalid module leaves the local shell usable.

For the initial migration install the new base bootfile and all network
files together. With the same build environment, run `sh build.sh network`
in this directory to rebuild just these files under `$Q9_ARM32_OUT/rootfs/DD`
(default `build/rootfs/DD`). For `Q9_DD_SUBDIR=ZERO`, copy the changed files
under `ZERO/MODULES` and `ZERO/CMDS` on the card. A RAM boot also reads
these files from the card unless an explicit test payload supplies a
module in RAM. Reboot to activate a replaced resident module.

The optional [SSH prototype](../../../docs/networking/tcpip-services.md#optional-ssh-prototype)
supports remote commands, file copies, verified module uploads and reboot.
Use [incremental deployment](../../../docs/networking/tcpip-services.md#remote-commands-and-incremental-deployment)
to build and compare selected components with a provisioned Zero.
It requires separate identity files and is excluded from the default image.
For burst control, deploy matching `wifipi` and `netip` modules and
reboot. The radio requests a single-frame receive window. The shared
TCP implementation applies that limit to each stream.
The running netd keeps its existing links. Changes to the kernel binding
or module ABI still require a matching base bootfile.

The [persistent TCP client calls](../../../docs/networking/tcpip-services.md#persistent-tcp-clients)
require the extended base binding and a matching `netip`. The existing
gateway ping, short queries and module installer still use the original interface.
Hostname ping needs the extended kernel query and netip. The
[BSD TCP API](../../../docs/networking/tcpip-services.md#bsd-tcp-and-http)
uses the corresponding sockman and netip readiness interface.
The `streamtest` command is built only for synthetic Wi-Fi tests in QEMU.

Compare `ident -q /dd/q9boot` with `ident -m netip` after connection.
The former lists the base image. The latter shows the loaded edition.

### Verified HTTPS

The default `wget` supports HTTP. For HTTPS set `Q9_WOLFSSL` to a clean
local wolfSSL 5.9.4 checkout and `Q9_TLS_ROOTS` to an absolute public PEM
CA bundle path before running `build.sh`. The build checks the pinned
revision and embeds length-prefixed DER certificates in `wget`. It does
not fetch dependencies. Review the library and CA bundle distribution
terms before shipping. Rebuild the command to refresh trust roots.

Install the `bcmrng` driver and `rng` descriptor in `/dd/MODULES`.
On a Zero without a backed clock, run `sntp` for UTC and `sntp enable`
for one background attempt per boot using `time.google.com`. Run
`sntp disable` to remove the startup entry. See the
[SNTP checks and limitations](../../../docs/networking/tcpip-services.md#synchronize-utc-with-sntp).
For offline use set UTC with `setime YY MM DD HH MM SS`. The client rejects an unset clock, drops
unusable roots and requires a verified peer certificate for the hostname.
There is no insecure override. Use `wget -O - https://www.cloudflare.com/.well-known/security.txt`
to display a response without writing a file.

Run the optional local TLS tests from this directory with an existing
OpenSSL CLI, Python and C compiler. They use disposable certificates
and a socket pair. No live network or hardware is needed.

```sh
python3 build_tls.py --wolfssl "$Q9_WOLFSSL" --roots "$Q9_TLS_ROOTS" \
    --tools "$Q9_TOOLS_ROOT" --out build --test
```

### Test TCP and UDP sockets in RAM

Use a Zero W with the modular SD layout, a working Wi-Fi profile and the
dedicated serial update link. Build with `Q9_RAM_SOCKETS=1` in addition to
`Q9_NETCHECK_SERIAL=1`, `Q9_USB_SERIAL_ID=04036001`, `Q9_WIFI_SD_PROFILE=1`
and `Q9_DD_SUBDIR=ZERO`. This selects the socket demo in place of the
installer for the RAM packet only. The normal SD bootfile still excludes
network modules. The RAM loader supplies the new base, `netip`, `sockman`,
`sock`, `ifconfig`, `netstat`, `tcpecho`, `ping`, `netcheck` and `wget`. It uses the installed Wi-Fi
driver and reads the existing local profile.

From Q9-OS on the Mac, use the verified serial device and LAN interface.

```sh
python3 -u tools/image/test_tcp_echo.py --ram "$OUT/system.q9u" --port "$DEVICE" --interface "$NIC"
```

Type `reboot` on the Zero. After the sender confirms the RAM boot and
pairing, run `tcpecho` at the new shell prompt. The server accepts two
connections on TCP 19009 restricted to the paired source IPv4 address.
The Mac checks each prefix while both clients are open, sends the rest,
half-closes, compares all 4,099 and 8,193 bytes and checks EOF. The server
exits after both clients or about two minutes. Source filtering provides
no cryptographic authentication. Use a trusted test LAN.

Run [`netstat -s`](../../../docs/networking/tcpip-services.md#network-statistics-and-recovery) for traffic rates, socket usage, drops and retransmissions.
Run `ifconfig` and `netstat -r -n` locally to inspect the interface and routes. The host
test prints no network addresses. A normal reboot returns to the installed
SD system.

### Paired shell demo

The ARM32 build includes two local pseudo-terminal pairs, `/pty0` and
`/tty0`, and `/pty1` and `/tty1`. The remote server is opt-in. Use the
same build flags as [the socket RAM demo](#test-tcp-sockets-in-ram).
The RAM payload includes `q9term`. Neither startup nor the default SD
distribution launches a listener. The new base adds six local modules,
so the older layout-preserving `netsetup` migration cannot install it over
a base without PKMAN. A RAM test needs no change to the card.

**Use a trusted LAN and trusted serial cable.** This is a development
console with the same access as a local shell. It authenticates records
with HMAC-SHA-256. Terminal text is plaintext. Keep passwords and other
sensitive data out of these sessions.

From Q9-OS on the Mac, run the following with the same `OUT`, `DEVICE`
and `NIC` settings as the socket test.

```sh
python3 -u tools/image/q9term.py --ram "$OUT/system.q9u" --port "$DEVICE" --interface "$NIC" --windows
```

1. Type `reboot` on the Zero. The sender waits for the USB serial update
   window, transfers the RAM image, then pairs during the next window.
2. When the Zero reports terminal pairing, run `q9term` at its shell.
   The Mac checks both prompts and two independent `echo` responses.
   With `--windows`, it passes the live sockets to separate Terminal
   windows. Without it, the check sends `exit` to both shells.
3. Use `exit` for normal logout, or Ctrl-] to disconnect. Each session
   can be opened once per pairing. The foreground service returns to the
   local shell when both sessions finish. The acceptance window is about
   two minutes. An inactive session expires after about 15 minutes.

The [terminal protocol and tests](../../../docs/networking/tcpip-services.md#paired-terminal-service)
describe the trust boundary. A regular reboot restores the SD installation.

### Install one networking module over Wi-Fi

`netget` is an opt-in development tool. The Zero needs a working network
and the trusted serial pairing cable. Build with `Q9_NETCHECK_SERIAL=1`,
`Q9_USB_SERIAL_ID`, `Q9_WIFI_SD_PROFILE=1` and `Q9_DD_SUBDIR=ZERO`.
The normal distribution puts the command in `/dd/CMDS`. Use
`sh build.sh network` to rebuild candidates separately. Each module
installation leaves the SD bootfile unchanged.

From Q9-OS, set OUT to the ARM32 build directory, DEVICE to the verified
Zero serial device and NIC to the Mac interface connected to the Zero's LAN.
For a one-time upgrade of an older modular card, use a trusted matching
Zero RAM build with the same root, profile options and boot module list.
Start the existing serial sender and type `reboot` on the Zero.

```sh
python3 tools/image/update_tool.py send "$OUT/system.q9u" --hub-boot --port "$DEVICE"
```

At the RAM shell, run `netsetup` with no arguments. It checks the existing
boot module identities, installs and reads back `/dd/CMDS/netget`, and
stages the base from the RAM stream. It refuses to overwrite a different
existing command. It rotates the current base to `/dd/q9boot.old`, replacing
the older backup, and verifies the new primary. Keep power connected.
Neither helper is part of the new base. Only the command persists on disk.
After setup succeeds, reboot from SD. A fresh distribution already includes
the required base and command and can skip this step.

For subsequent network updates start this command before issuing `reboot`
on the Zero.

```sh
python3 -u tools/image/netcheck_peer.py "$OUT/netip.mod" --module netip \
    --interface "$NIC" --port "$DEVICE"
```

Add `--ram "$OUT/system.q9u"` for a temporary RAM session on older
cards without installing the new base. At the shell after pairing, run
`netget netip`. The other supported target is `wifipi`. Select the same
name on both ends. The sender pins one SHA-256 digest through the
physical cable at boot. The installer checks that digest independently of
the Wi-Fi bytes, then checks module identity, header, size and CRC.
Use a trusted Mac and trusted builds. The digest does not attest authorship.
Only the selected file is served. The transfer is unencrypted.

The installer requires a valid existing module and accepts up to 64 KiB.
It creates a new `.new` file exclusively, closes and rereads it, renames
the current module to `.old`, publishes the new file and checks it again.
An identical file skips installation. A failed final rename attempts to
restore the original. FAT provides no transaction across these renames.
Keep power connected. If interrupted, check both files and restore the
verified `.old` under the original name before retrying. Clear a leftover
`.new` only after confirming the primary is intact. Reboot and use
`ident -m netip` and `ping` to check activation. Active modules stay linked
until reboot. A failed radio or protocol module may require SD recovery.

### SD controller handoff and wireless discovery

The read-only firmware loader uses SD1 (EMMC/SDHCI) on GPIO48–53 to
read the bootfile. Once that read finishes, the resident `sdpi` driver
gates SD1's clock and routes the same pins to BCM2835 SD0 (SDHOST).
Both controllers share the SDHC/SDXC card protocol and use single-sector
PIO. Only SD0 services the running system's disk requests.

After the FAT volume mounts, the optional `wifipi` module checks the board
revision and the SD0 pin assignment. On a Zero W it powers the radio,
routes SD1 to GPIO34–39 and reads the common SDIO identification tuple.
The probe prints the vendor ID, device ID and function count on the boot
console. On the tested Zero W the card reports `02d0:a9a6` with two
functions. For that ID the Broadcom driver enables function 1, requests
the low-power clock and reads ChipCommon over CMD53 to distinguish
silicon revisions. A plain Zero skips the probe. A missing radio or failed
upload leaves the local shell available.

For the Zero W with ChipCommon `1541a9a6`, the development driver expects
the following files under `/dd/SYS/WIFI` from Debian's
[firmware-brcm80211 20250410-2](https://packages.debian.org/trixie/all/firmware-brcm80211/download).
Resolve the package symlinks to regular files on FAT. These files are
external to the Q9 build.

- `brcmfmac43430-sdio.bin`
- `brcmfmac43430-sdio.raspberrypi,model-zero-w.txt`
- `brcmfmac43430-sdio.clm_blob` (regulatory configuration)

The driver checks the image and settings sizes and CRCs before holding the
radio CPU in reset. It enumerates the cores, checks SOCRAM capacity and
verifies every transfer by reading it back. Function 1 uses at most 64
bytes per CMD53. After releasing the CPU it requests the high-speed clock,
enables function 2 and checks the SDPCM version in the mailbox. A ready
message only proves firmware startup. The driver then requests `ver` over
the SDPCM control channel and sends the CLM data using `clmload`. The
physical Zero W returned mailbox `00040008`, a firmware version string and
success for all 4,733 bytes of CLM data.

The development probe then starts a passive escan. It listens on the
firmware's permitted channels without requesting association. An eight-second
deadline bounds event collection. The report counts distinct BSSIDs
(up to 32) without printing names or addresses. Several access points may
advertise one network. An incomplete scan is marked explicitly.

Build with `Q9_WIFI_TEST=1` for the optional startup test on a Zero W.
After a successful scan with a USB keyboard attached, press J alone within
90 seconds to join, or Return to skip. At the two hidden prompts enter
the SSID (1–32 printable ASCII bytes) and WPA2-Personal CCMP passphrase
(8–63 printable ASCII bytes) on the local USB keyboard. Return submits each
field, Backspace edits it and Escape cancels. The test only accepts
an exact name found in the passive scan. Hidden networks and access points
missed by the scan cannot be tested this way. Key repeat is disabled during
entry and empty Returns are ignored. Never enter these at the shell.
Q9 clears the input buffers and does not save a profile. The radio retains
session state while connected.

After the firmware confirms association and key negotiation, the shared
IPv4 service requests a DHCP lease. The resident `netd` kernel task
retries failed lease acquisition with backoff. At the shell, run `ping` with no arguments. Each call
asks netd to resolve the assigned on-link gateway and send a fresh echo.
The reply number identifies the request. Time is measured from the ICMP
transmit attempt, including driver and polling delays. Gateways can block
ICMP even if DHCP works. Rebooting loses the session. No profile is saved.

The optional [SD profile reader](../../../docs/networking/bench-profile.md)
is disabled by default. Its emulator test uses disposable media and a fake
station. The separate hardware build requires an isolated ZERO root and
explicit opt-in. With this profile, the driver keeps a copy of the binary
key in RAM for automatic reassociation. Do not include a profile in a distribution or serial image.

Set `Q9_TEST_BRCM_DIR` to the host directory containing
the files to include simulated upload and mailbox tests in the shared suite.

Run `sh manager/tests/run_shared_io_tests.sh` from the repository root for
the controller and SDIO register tests. QEMU exercises the handoff and
the no-radio path. Physical verification requires seeing the SDIO ID and chip revision
and then reading `/dd/q9boot` with `ident -q /dd/q9boot` from the shell.
A valid bootfile that fails after handoff will not automatically trigger
the loader's integrity fallback. With power off, restore the saved bootfile
on the card if necessary.

### Shell and windows

IOMan attaches /term through SCF. The SD adapter exposes only the boot partition to FATFM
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

## Optional USB host serial updates

The Zero's DWC2 port stays in host mode. The USB serial adapter shares the
hub with HID devices. Its serial end connects to a compatible serial port
on the development machine. Use the existing pinned TinyUSB checkout.

Build with `Q9_USB_SERIAL_ID=04036001` for an FTDI 0403:6001 device, or use
`single` on an isolated development hub with one serial interface. This
enables TinyUSB CDC host support and the existing FTDI, CP210x, CH34x and
PL2303 class support. It also generates `system.q9u`. Multiple matching
interfaces disable the receiver. The default build omits the receiver.

The US232 on the test bench reports `0403:6001` with `bcdDevice=0200`.
The pinned CDC host driver rejects this revision. The build applies
`driver/usb/bcm/us232.patch` to a generated copy only. For this ID and
revision the updater uses channel zero and limits the line rate to
115200 (integer divisor 26). The `04036001` emulator test substitutes
this descriptor revision on the virtual FTDI device.
The USB VID/PID list identifies enumerated devices. Only the separate
serial status line indicates whether a serial interface mounted.

Install the matching `q9boot` on the card once. On a trusted connection,
start the sender on the confirmed Mac port before powering up the board:

```sh
python3 tools/image/update_tool.py send kernel/ports/arm32/build/usbserial/system.q9u --hub-boot --port "$Q9_PORT"
```

The sender waits for a Zero-specific banner before sending the monitor
command. The development receiver waits 1.5 seconds for that command.
The existing updater verifies the complete payload before jumping to RAM.
The ARM32 boot stream includes the shared Q9-Tools `reboot` program.
Start the sender on the Mac first, then enter `reboot` at the privileged
`q9$` prompt. This resets the board through the watchdog. The SD bootfile
must include the USB receiver. Without a sender, that SD build continues
to the shell. A RAM transfer leaves both SD boot slots unchanged, so an
older card may still need a power cycle if its shell lacks `reboot`.
Use `Q9_USB_SERIAL_ID=single` with
`test.py` to run a simulated USB serial transfer using a socket pair.

## Optional development UART boot

Build with `Q9_UART_UPDATE=1` to include a 1.5-second UART update window
before the radio probe and generate `system.q9u`. This option is off by
default. It requires the Zero's GPIO14/15 UART at 115200 8N1. A USB serial
adapter on the Zero's host hub is a different device.

The update window announces itself on UART only. Build with
`Q9_BOOT_DEBUG=1` to include kernel and hardware boot diagnostics.

With the development bootfile installed, start the sender on a confirmed
Mac port before powering up the board. For example, from Q9-OS with
`Q9_ARM32_OUT=build/net` and the verified port in `Q9_PORT`:

```sh
python3 tools/image/update_tool.py send kernel/ports/arm32/build/net/system.q9u --uart-boot --port "$Q9_PORT"
```

This uses the existing RAM updater. The packet includes the full module
stream and the running system still mounts the card for files. No boot
slot is written. Power cycling restores the SD build.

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
