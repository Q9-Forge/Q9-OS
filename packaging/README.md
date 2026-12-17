# Q9 distribution inventory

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

Pi Zero keeps q9sh for loader validation and picprobe for the kernel self-test.
Its four networking modules are in MODULES. The SD tree needs CMDS/reboot
when upgrading from an older build. RAM recovery includes its own copy.

`--stage` hashes declared paths only. On the two Pis it also checks boot
module CRCs and order. Checkout IDs describe the local repositories at
inventory time and cannot certify a prior build or uncommitted changes.
Use a fresh build from clean pinned checkouts for release. The DD tree is
not a flashable image. See ../tools/image/RELEASE.md for release requirements.
