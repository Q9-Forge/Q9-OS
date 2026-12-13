# Proposed Q9 public releases

A first-time user should be able to download one file for their machine,
write it to removable media, and boot to a graphical shell without a source
checkout, a serial cable or an existing Q9 installation.

## First release candidate

Start with the Pi 400. Publish a compressed whole-card image containing a
partition table, a FAT32 volume, the tested firmware and board files,
`config.txt`, `q9pi400.img`, `q9boot` and the verified distribution.
Use the existing root `startup`, `CMDS`, `SCRIPTS`, `SYS` and `GAMES`
layout. The current ZIP is a file bundle for prepared media. A release
builder must also supply and verify the boot partition and firmware.

Provide one download button, the minimum card capacity, a checksum and a
one-page guide. Show the user how to select the local image in Raspberry Pi
Imager, confirm the removable card by capacity, write and verify it, then
boot the Pi. Warn that writing replaces the card contents. Show the expected
first screen and how to run `help`, `wgrid`, `games`, `mdir` and `mfree`.

## PC trial image

Target legacy BIOS PCs, initially the OptiPlex 9010. Label the firmware
requirement on the download page. Keep recovery media separately named.
The current 8 MiB recovery image has a 2 MiB RAM disk and two bounded
boot banks. It can select an existing SATA bootfile and system directory.

For a public trial, explicitly bypass SATA selection in both the loader and
SYSGo. Boot a self-contained desktop into RAM with `/dd` on `/r0`. Fit a
small selection of demos within the bank and memory limits, or extend the
loader to read a separate bounded payload. Reject an oversized build.
Show that session changes disappear on restart. Test with no disk, an
unrelated disk, and an existing Q9 disk. Require unchanged disk contents
in all three cases. Defer internal installation to a separate opt-in flow.

### Reproduce the PC feasibility test

With a staged [PC distribution](x86/README.md) and the default four
game files available, run this from Q9-OS.

```sh
python3 tools/image/x86/test_ram_desktop.py tools/image/x86/build/optiplex
```

The test builds a temporary USB image and boots it with 64 MiB of RAM
and no internal disk in QEMU. The initial build fit 107 files in the
2 MiB RAM disk with roughly 565 KiB left. It exercised the desktop,
resource reports, AGI, Z-machine and Kalah. The four default game files
are test inputs. Public inclusion still requires review.

## Release pipeline

1. Keep a release manifest in Q9-OS under tools/image. Pin Q9-OS, Q9-Tools
   and Q9-Games by commit in the published build record, along with the
   toolchain and every external input including firmware. Build in clean
   directories without local game catalogs or developer settings.
2. Define a public profile using the shared distribution catalog. Include
   only material cleared for redistribution with notices. Fail closed on
   missing provenance. Keep privately supplied story files and game
   resources out of the build and generated menus.
3. Feed verified files to a small media builder for each platform. Reopen
   the final image, verify partition bounds, boot configuration and file
   hashes, then run existing distribution checks on extracted files.
4. Boot the exact release candidate in supported emulators and cold boot
   it on real hardware. Verify the graphical shell, keyboard, mouse, sound,
   aliases, demos and reboot. On Pi test file persistence as well.
5. Publish the tested artifacts together in one versioned Q9-OS release.
   Include SHA256SUMS, a signature, licenses, build record, tested hardware,
   known limitations and recovery instructions. Promote the tested bytes
   unchanged. Retain the preceding release.

## Updates

Keep serial ddsync for development. For users, plan an offline update
bundle with a signed manifest identifying target, version, supported
predecessors and managed files. Check compatibility, free space and hashes
before writing. Preserve user files and locally edited startup settings.
Stage files, verify readback and switch boot files last. Require a tested
recovery path after interruption before offering in-place upgrades.
