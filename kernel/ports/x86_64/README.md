# Q9 x86-64 on QEMU and PCs

With Q9-Tools alongside Q9-OS (or Q9_TOOLS_ROOT set), build from Q9-OS.
With Clang, LLD, LLVM tools, Python and QEMU installed, run

```sh
sh kernel/ports/x86_64/build.sh /tmp/q9-x86-64
python3 kernel/ports/x86_64/test.py /tmp/q9-x86-64
python3 kernel/ports/x86_64/test_desktop.py /tmp/q9-x86-64
qemu-system-x86_64 -machine pc -cpu max -m 8192 \
  -kernel /tmp/q9-x86-64/shell.elf -initrd /tmp/q9-x86-64/q9boot \
  -nic none -nodefaults -display none -serial mon:stdio -no-reboot
```

At the serial prompt try `echo hello`, `q9sh`, then `exit` to resume the
parent. Ctrl-A then X quits QEMU. This QEMU command attaches no disks or network.
Use shell built-ins and the resident Q9-Tools commands mfree and mdir.

## USB hardware test

The build also generates q9-usb.img, an 8 MiB raw image for a dedicated
test stick. It reuses the PC dual-bank BIOS loader with a 64-bit firmware
map limit. The 32-bit USB entry stages the stream in RAM and hands off to
the same Multiboot shim as QEMU. Select legacy USB from the F12 menu.
The BIOS requests 1920×1080 XRGB8888 VBE when available and falls back to
1024×768. Existing installations need a matching BIOS loader to select
the larger mode. COM1 at 115200 8N1 shares the
primary session with the local console. The Multiboot path has no BIOS
video handoff and can run headless. Use a trusted serial connection.

The diskless image includes the standard console.fnt and cursor GP streams
in sysgo so it can load them through SCF without a filesystem. Disk-backed
systems should use /dd/startup and the files in /dd/SYS. Use `window mouse`
and `window size` to inspect the primary window. The `reboot` command
resets the PC. Choose the USB stick again if the BIOS defaults to SATA.

On an OptiPlex 9010, mfree -e reported 31.94 GB usable in seven segments,
including 28.47 GB above 4 GiB. mdir and echo worked on the serial shell.
The USB image boots entirely from RAM. On first access to /h0 the
native rbahci module probes port 0, validates both GPT copies and selects
the Q9 slice. The /h0 descriptor selects an already bounded volume and
FATFM can read and write its FAT32 filesystem. The driver limits block
access to that slice. No raw disk descriptor is installed. Try `dir /h0` and
`dir /h0/CMDS`. The commands on an existing 32-bit installation have a
different ABI and cannot run on the native 64-bit kernel.

The e1000 driver exposes Ethernet to the shared netip stack through /net
and /sock. Run `ping` to request a DHCP lease and test the gateway, then
`netstat` to check frame counters. The USB build also includes `dnslookup`
and `tcpcheck`.

## Boot and runtime

Multiboot v1 enters the 32-bit shim, which checks CPUID and builds a 64 GiB
identity map with 2 MiB pages before switching to long mode. The common PC
memory map converter excludes firmware reservations. The shared native
kernel validates the raw boot stream supplied as a Multiboot module,
compares its sealed kernel with the linked image and places modules in RAM.
Always use shell.elf and q9boot from the same build.

The PC supplies a platform module, PIT ticker, COM1 bus and CPU bindings.
The scpc console uses the native window console driver with usbpc, pcvideo
and WINMAN. Drivers with RIP-relative statics receive a private contiguous
copy of their image and BSS. The xHCI driver requests memory below 4 GiB.
IOMan, SCF, sc16550, sysgo and q9sh use common sources. The 16550 polls for
input. General registers only. Two NOPs and INT 0x80 form a four-byte
restartable call. The experimental module sync is 0x3658. The shell uses
private stack state. The optional SSH build uses per-process writable data.

This is a trusted-code development image. The kernel image, loader, and
tables remain supervisor-only. User mode can read the immutable module
pool and write the shared RAM arena, including other allocations. There
is no process isolation. Keep it off internal disks.

## Tests

multiboot.elf is the separate CPU test image. It rejects a 32-bit CPU,
probes high RAM, and exercises the IOMan fiber ABI, two user stacks, a
restarted system call and a privileged-instruction fault at 128 MiB, 4 GiB,
8 GiB and 32 GiB. The shell and BIOS tests use real runtime dispatch at 128 MiB and
8 GiB, exercise fork/wait/exit and reject a corrupted boot stream.

The desktop test boots the BIOS image with VBE and an emulated xHCI
controller. It injects keyboard, mouse motion and button events through
QMP and checks serial output and actual framebuffer changes.
`test_keymap.py` boots a staged native disk build and types on the USB
keyboard with the built-in layout, after `setkey de` and after `setkey us`.

For a cross-port storage test, supply the new USB image and a 32-bit USB
image containing q9format. Only a temporary sparse disk is formatted.
The test reads a 32-bit-created file, creates a second file, checks that
it survives a reboot, deletes it and verifies the original file and
neighboring sectors. It then damages the backup GPT and checks rejection.
The network test checks gateway replies, counters and the missing NIC case.

```sh
python3 kernel/ports/x86_64/test_network.py /tmp/q9-x86-64
python3 kernel/ports/x86_64/test_sata.py /tmp/q9-x86-64/q9-usb.img /path/to/32bit/q9-usb.img
```

## Optional SSH test on a disposable FAT volume

Use a fresh output directory. This profile names the Q9 volume /dd, so
only use it with a dedicated native volume. The standard standalone build
retains /h0. Never install native commands over the 32-bit CMDS tree.

```sh
Q9_X64_SSH=1 Q9_WOLFSSL_ROOT=/path/to/wolfssl Q9_WOLFSSH_ROOT=/path/to/wolfssh \
  sh kernel/ports/x86_64/build.sh /tmp/q9-native-ssh
python3 kernel/ports/x86_64/test_ssh.py /tmp/q9-native-ssh /path/to/32bit/q9-usb.img
```

The build requires the pinned local sources in tools/q9build/wolf.py.
It stages q9ssh, ssh and scp in rootfs/DD/CMDS. The bootfile includes
the Ethernet stack, PTYs, hardware RNG and an external echo for remote
execution. A program with RIP-relative writable statics runs from its own
copy of the code followed by its initialized data and BSS. Ordinary
programs still use shared code.

The test uses a temporary disk and generated keys. The 32-bit image
provides q9format and ddsync. The test boots 64-bit Q9, uses loopback
forwarding and checks both OpenSSH and Q9 peers. No keys or autostart
lines are provisioned by the build.

## Native disk distribution

Use a fresh output directory. This profile uses the shared FATFM logical
root option to map /dd to Q9X64 on the GPT Q9 volume. The volume root
can retain an independent 32-bit installation.
The same `rbahci` driver serves ports 1 through 3 as `/h1` through `/h3`.
Each descriptor selects its port and mounts a GPT-validated Q9 volume on
first access.

```sh
Q9_X64_DISK=1 sh kernel/ports/x86_64/build.sh /tmp/q9-native-disk
python3 packaging/inventory.py x86-64-disk --stage /tmp/q9-native-disk/rootfs/Q9X64
python3 kernel/ports/x86_64/test_disk.py /tmp/q9-native-disk
```

For SSH, add the environment variables from the optional SSH build above
and pass --ssh to inventory.py. Q9X64/SYS requires its own identity and
authorization files. The stock startup procedure loads drivers and
descriptors and leaves the SSH service off. The disk profile retains sctty even without SSH so a base
upgrade can still run an existing SSH installation. All three SSH commands run from /dd/CMDS.

The BIOS shim uses the PC AHCI and read-only FAT loader. It requires
Q9X64/SYS/q9ready and checks CRCs, module order, types, names and the
Q9L1 handoff. It tries Q9X64/q9boot, then Q9X64/q9boot.old, then its
embedded stream. The embedded stream still needs the disk command tree.
Keep independent standalone recovery media. A valid kernel that hangs
after selection needs manual recovery. CRCs detect corruption and do
not authenticate code.

Q9L1 puts the kernel's linked long-mode startup code inside the sealed
kernel module. After the entry jump at 0x800, offsets 0x808 and 0x80c
hold the Q9L1 tag and little-endian byte count. The shim at 0x810 loads
at 1 MiB with entry at +16. The kernel loads at 4 MiB. Its image, BSS
and 64 KiB stack must fit below the staging area at 6 MiB.

Older disk loaders require a one-time installer upgrade. After that,
keep a known working Q9L1 bootfile and send a replacement from the
same disk profile through the existing authenticated SSH service.
Use the Mac's Ethernet or Wi-Fi interface name in place of en0.

```sh
python3 tools/image/q9ssh.py --identity ~/.ssh/q9-dell --discover en0 --send /tmp/q9-native/q9boot --reboot
```

Check SSH and the console after restart. To revert while SSH works,
repeat with the saved bootfile named q9boot. A changed boot inventory
or handoff format still requires a matching installer. Never move BIOS
files referenced by a boot sector.

For a simulated round trip, supply an SSH-enabled disk build as the
second argument and a differently optimized base build as the third.
The test reads physical kernel memory after each restart.

```sh
Q9_X64_OPT=-Os Q9_X64_DISK=1 sh kernel/ports/x86_64/build.sh /tmp/q9-small
python3 kernel/ports/x86_64/test_ssh_upgrade.py /tmp/q9-native /tmp/q9-ssh /tmp/q9-small
```

The disk test uses a temporary GPT disk, a conflicting volume root,
emulated Ethernet and HD Audio. It exercises primary, backup and
embedded boot with the NIC absent on the final run.

## Native disk profile

From Q9-OS use a separate, empty output directory.

```sh
Q9_X64_DISK=1 sh kernel/ports/x86_64/build.sh /tmp/q9-native
python3 packaging/inventory.py x86-64-disk --stage /tmp/q9-native/rootfs/Q9X64
python3 kernel/ports/x86_64/test_disk.py /tmp/q9-native
```

The native FAT root is Q9X64. The loader checks q9boot, q9boot.old and
then the embedded fallback. The fallback still needs the disk for commands.
Keep the 32-bit root intact. Its modules cannot run under the 64-bit kernel.
The startup procedure loads modules before using the desktop. Use the
standalone build for removable trial media. Neither build installs an MBR
on a physical device.

For a private build, set Q9_X64_SSH=1 and point Q9_WOLFSSH_ROOT and
Q9_WOLFSSL_ROOT at the local dependencies. Add --ssh to the inventory
check. The build supplies no keys and does not enable remote logins.

## UEFI boot from the native SATA volume

Build the native disk profile, then package its boot stream and disk stage as
an x86-64 EFI application. Clang with the Windows x64 target and `lld-link`
are required.

```sh
Q9_X64_DISK=1 sh kernel/ports/x86_64/build.sh /tmp/q9-native-uefi
sh kernel/ports/x86_64/uefi/build.sh /tmp/q9-native-uefi
```

Launch `q9x64.efi` from a FAT filesystem visible to the UEFI firmware. Add
a separate firmware boot entry for it. Q9 still mounts the dedicated Q9 GPT
partition on SATA port zero as `/dd`. The loader tries 3840×2160, 1920×1080,
then 1024×768 over GOP and prints the firmware's mode list and selected
framebuffer on COM1. It requires a linear XRGB8888 framebuffer below 4 GiB.

The EFI loader reads the usual `Q9X64/q9boot` and `q9boot.old` files on the
Q9 partition. A bootfile built before UEFI support will be skipped in favor of
the boot stream embedded in the EFI application. The separate legacy BIOS
entry still accepts those earlier bootfiles.

Run the QEMU test with disposable SATA disks and locally available OVMF
firmware, such as the EDK II images bundled with QEMU.

```sh
python3 kernel/ports/x86_64/test_uefi.py /tmp/q9-native-uefi /path/to/qemu/firmware
```

For the standalone IA32 EFI image and physical boot checklist, see [First boot on the 2006 Mac Pro](MACPRO11.md).
