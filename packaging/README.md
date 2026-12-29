# Q9 distribution inventory

See the [PC installer guide](../cmds/install/README.md) for legacy BIOS USB images, disk requirements and recovery.

Run from Q9-OS with the matching Q9-Tools checkout next to it or set
`Q9_TOOLS_ROOT`. No cross compiler is required to inspect the selections.

```sh
python3 packaging/inventory.py compare
python3 packaging/inventory.py pizero
python3 packaging/inventory.py pi400 --wifi --desktop
```

`bom.json` lists modules in boot order after the kernel. An @ reference
expands a group. A $ reference binds a descriptor, hardware selection or
command catalog. Command duplicates collapse in first-use order. Duplicate
boot modules are errors. Counts include the kernel. The inventory covers
the OS selection before game, firmware, SSH and user overlays. The x86
desktop builder adds the game catalog from Q9-Games separately.

## Build a Pi 400 trial tree

Use a clean output directory and a new destination. The package command
reads compiled modules and rebuilds the sealed kernel-first boot stream.
It leaves the developer build intact and generates a stock root startup.
The manifest goes outside DD.

```sh
Q9_TINYUSB_ROOT=/path/to/pinned/tinyusb Q9A_BOARD=pi400 sh kernel/ports/arm64/build.sh build/pi400
python3 packaging/inventory.py pi400 --package build/pi400 build/DD > build/pi400.json
python3 packaging/inventory.py pi400 --stage build/DD
```

The base bootfile includes the console bindings, serial shell descriptor,
pipes, storage and sysgo. The shell and
utilities run from CMDS. Add `--desktop` for sound. Add `Q9A_WIFI_PROBE=1`
to the build and `--wifi` to packaging for the network service dependencies
and six disk commands. Supply the same flags when checking a tree.
The developer build keeps its recovery and resident options. Use a fresh
kernel with the new loader for distribution. The package puts the numbered
window descriptors, /w selector and optional audio and network modules in
/dd/MODULES. The Wi-Fi profile retains sctty because its static SCF entry
does not implement the relocatable driver ABI. Firmware, credentials and
an automatic Wi-Fi join are outside the package.

The root startup explicitly loads the selected modules in dependency order.
For a manual load, use e.g. `load -d /dd/MODULES/sndfm`. Opening a missing
device does not trigger a filesystem lookup. Remove a feature's load lines
to defer it. Replace an unused module by releasing its explicit link with
`unlink`, checking mdir, then loading the replacement. An attached device
can retain links until reboot. Loading a file with an already linked name
does not replace live code.

On ARM64, disk-loaded I/O modules share a 1 MiB pool inside the existing
privileged kernel reservation. The normal process arena is writable by
EL0, so ARM disallows EL1 instruction fetch from it. This pool holds module
images only. Driver instance state still comes from the regular allocator.

Native ARM64 and RV64 require superuser access for explicit I/O module
loads. Use trusted media only. CRC checks detect damage, not authorship.
Execute mode, sticky requests, mixed program/I/O bundles, legacy static
drivers and kernel modules are rejected for these loads.

To run the sound integration test, build a separate Pi 400 tree with
`Q9A_SOUND_DRIVER=sndnull` and run the following with a local DriveWire
server and QEMU. The test uses the null sink without physical audio.

```sh
Q9A_IO_TEST_BUILD=build/pi-null Q9A_DRIVEWIRE_SERVER=/path/to/drivewire-server \
  python3 kernel/ports/arm64/tests/module_loading_test.py
```

Pi Zero loads q9sh from CMDS and keeps picprobe for the kernel self-test.
Use a matching q9zero.img and q9boot when upgrading. Older loaders require
a resident shell. RAM recovery still embeds q9sh and the deferred modules.
Its four networking modules are in MODULES. The SD tree needs CMDS/reboot
when upgrading from an older build. RAM recovery includes its own copy.

`--stage` hashes declared paths only. On the two Pis it also checks boot
module CRCs and order. Checkout IDs describe the local repositories at
inventory time and cannot certify a prior build or uncommitted changes.
Use a fresh build from clean pinned checkouts for release. The DD tree is
not a flashable image. See ../tools/image/RELEASE.md for release requirements.

### Local trial media

From Q9-OS, provide staged builds and the two firmware directories matching
the hashes in release.json. Use a new output directory for each profile.

```sh
python3 packaging/release.py --version dp1-local --profile standard --out ../trial-standard \
  --build x86-64="$PC64" \
  --build pi400="$PI400" --build pizero="$ZERO" --build arm64-virt="$VIRT" \
  --build riscv64="$RV" --build esp32=kernel/ports/esp32/build --build x86="$PC" \
  --firmware pi400="$PI400_FW" --firmware pizero="$ZERO_FW"
(cd ../trial-standard && shasum -a 256 -c SHA256SUMS)
```

Open index.html in the output folder to choose a device. It and INSTALL.md
list just the artifacts that were built. Use an unmodified standalone
x86-64 build for PC64. This target is available only in standard.
The disk and SSH profiles are excluded from live media.

SD images (Pi 400, Pi Zero) hold a 128 MiB FAT32 volume with 512-byte clusters.
`--fat-size MIB` (64–16384) sets another size; above 512 MiB the volume uses
4 KiB clusters, for example `--fat-size 4096` for 4 GiB. The image file grows
accordingly, while the compressed download stays small.

Use minimal for the smaller command set. Complete requires a reviewed games
manifest and notices. Packaging reuses compiled binaries, including ESP32
modules. Rebuild from pinned sources before publishing. The preview omits
Wi-Fi firmware, personal profiles and SSH keys. See INSTALL.md for media use.

### Experimental PC Ethernet

Build a separate RAM-rooted diagnostic image with the common network service
and socket manager. The driver currently matches Intel 8086:100e and 8086:1502.
No external network or physical disk is needed for the QEMU tests.

```sh
Q9X_USB_BOOT=1 Q9X_RECOVERY_ONLY=1 Q9X_ETHERNET=1 \
  sh tools/image/x86/mk_x86_image.sh /tmp/q9-pc-net
python3 tools/image/x86/test_ethernet.py /tmp/q9-pc-net/q9-usb.img
```

## Compare port layouts

Run `python3 packaging/inventory.py audit` for a JSON comparison of the
declared base profiles. The common list is the intersection of nonempty
CMDS catalogs. For each target the report counts a resident module with
the same name as a catalog command as available. It also lists duplicate
placements, extra commands, disk modules, other files and boot order.
These are packaging declarations. Use `--stage` on a specific target
to check a built tree. Optional feature profiles can change the totals.

The standalone x86-64 BIOS profile embeds its commands and Ethernet in
the boot stream. Its SSD files are q964bios.sys and q964ram.sys. The
32-bit files can coexist on the same FAT volume. Each PC ABI requires
its own compiled command and module set.

### Boot reduction checklist

Keep the kernel, platform services, initial console, system storage chain
and sysgo available before the first disk load. Confirm that the shell
and load command can run from the intended volume. Load optional managers
and drivers before their descriptors, then start services. Test with the
network absent. Keep a separate recovery profile for disk failures.

| Target | Current base boot count | Next dependency to verify |
| --- | ---: | --- |
| Pi 400 | 20 | The Wi-Fi package adds sctty. Its SCF entry still needs a disk-loadable binding. |
| Pi Zero | 14 | Root startup loads window descriptors and pseudo-terminal support. |
| x86 BIOS | 29 | The USB preview loads window descriptors and sound from MODULES. The recovery build keeps 40 modules. |
| x86 IDE | 17 | Root startup on RBF. Physical boot verification pending. |
| x86-64 | 41 | Keep standalone USB boot independent of SSD files. |
| x86-64 disk | 19 | Load networking and sound from MODULES on the native volume. |
| ESP32 | 16 | Root startup on mapped flash. Physical boot verification pending. |
| RISC-V 64 | 13 | Keep the RFM path and its transport available until the first remote load. |
| ARM64 virt | 16 | Check the remote execution directory and dependencies before moving pipes and window selection. |

The optional SSH group consists of q9ssh, ssh and scp. The Pi Zero,
Pi 400, x86 BIOS and x86-64 builders share that command list. The
x86-64 test profile uses /dd for a dedicated FAT volume and stages the
three commands in CMDS. The SSD profile loads networking from MODULES and keeps sctty resident so upgrades preserve existing SSH terminals.
The base profiles do not include private keys, host aliases or an SSH
startup entry. A target with no configured network interface and entropy
source is not ready for this group.

### Test the downloads

Run `python3 packaging/smoke.py ../trial-standard` on a trusted local build.
Use `--target pizero` or another supported target for a single download.
The checks use Python 3.12+, QEMU, mtools for the Zero, and a DriveWire
server supporting --bind for the virtual machines. Put drivewire-server
on PATH or set Q9_SERVER to an absolute executable path.

The test checks the package digest, unpacks it in a temporary directory,
boots to the common shell banner and runs mdir and mfree. PC tests use
USB snapshots. The Zero test loads the packaged firmware entry image at
0x8000 and presents the partition on a sparse 4 GiB SDHC card. It bypasses
the GPU firmware. Physical Pi 400 and ESP32 startup need separate verification.

## Resident applications without I/O

For an embedded image, set `initial_program` in init to a resident application,
leave `ioman`, `console` and `system_device` empty, and set `paths` to zero.
Omit I/O-dependent extensions. The application starts without standard paths.
There is no fallback search on disk. A console image instead starts `sysgo`,
which opens the configured terminal for update and duplicates it for output
and error before starting the shell.

To exercise the embedded case, run `python3 kernel/tests/test_embedded.py BUILD_DIR`
against either an x86 USB recovery build or an x86-64 standalone build. The
test assembles a temporary image and runs a resident reboot command in QEMU.
It does not change the desktop packages or install anything on a device.

### Offline installation and first use

The preview includes a standard-library Python 3.12+ installer. From the
download directory run `python3 install.py` for targets and `python3 install.py
pizero` to check a specific download. SHA256SUMS detects corruption. Obtain
the installer and hashes from a trusted source. The hashes are unsigned.

* `python3 install.py pizero --output zero.img` creates and verifies a new
  file suitable for an image writer. Existing files are never replaced.
* `python3 install.py arm64-virt --output guest` extracts the emulator
  into a new folder. Use `sh guest/Q9/run.sh` with the existing host tools.
* `python3 install.py esp32 --output board.bin` prepares the flash binary.
  Use your existing ESP32 flasher at offset 0.
* On macOS, `--disk /dev/diskN` instead of `--output` selects a whole
  removable disk. Check the exact disk number with `diskutil list`. This
  operation requires write access and erases the partition table after
  confirmation. It verifies the image range and ejects on success. It
  leaves any sectors past the image untouched. Keep the disk connected
  throughout. The PC images boot from USB without installing to an SSD.

At the first prompt run `setup`. Use `setup path` for a working-directory
prompt, `setup delete` for forward DEL, and e.g. `setup -0600` to export
TZOFFSET. The offset is a shell preference. It does not convert system time
or implement daylight saving. `setup simple` and `setup erase` restore the
standard prompt and backspace behavior. Use `setup save` to create
`/dd/SYS/setup.cfg`. Use `setup reset` before replacing it. The fixed
12-byte record holds only preferences and cannot run commands. The next
interactive shell reads it. Existing environment settings can take priority.
A live RAM volume loses changes on reboot. The standalone x86-64 shell has
no settings volume. Network tools are reported by file presence only.
No keys, credentials or startup services are configured.
