# Pure Q9 x86 Image (`tools/image/x86/`)

Builds and boots a 100% Q9-native 32-bit x86 system image with a Q9Boot module stream at `/dd/q9boot` on the RBF IDE disk. QEMU's Multiboot loader reads that stream and loads its kernel module.

## Components (the kernel-first Q9 module stream is `/dd/q9boot`)

| Component | Source | Role |
|---|---|---|
| `kernel` | `kernel/kernel_x86/kernel.mod`, first in `q9boot` | File-backed image validated and loaded at 1 MiB; BSS is reserved separately and zeroed at entry |
| `platform` | `kernel/kernel_x86/platform.S` | x86 PIC/PIT platform operations, loaded and bound as a Q9 system module |
| `/dd/q9boot` | `kernel.mod` + the 14 boot modules | Unpadded, kernel-first concatenation of Q9 modules, matching the other ports' bootfile format |
| `q9boot.elf` | `kernel/kernel_x86/q9boot/` | QEMU Multiboot loader; receives the `/dd/q9boot` stream from the launcher, validates its modules, prepares free RAM ranges, and enters the kernel |
| `q9kernel.elf` | `kernel/kernel_x86/` (`release`) | Linked kernel image used to produce the flat `kernel` Q9 module |
| `init` | `tools/image/x86/init.S` | System configuration (`ioman`, `/term`, `/dd`, `sysgo`) |
| `ioman` | `ioman/ioman_common/` + `ioman/ioman_x86/` | Shared I/O manager core with x86 entry code |
| `scf`, `sc16550`, `null` | `manager/scf/scf_common/` + `manager/scf/scf_x86/`, `driver/scf/` | SCF file manager + COM1 16550 UART + null driver |
| `pipeman` | `manager/pipe/pipe_32/` + `manager/pipe/pipe_x86/` | Pipe file manager (`/pipe` anonymous & named FIFOs) |
| `rbf`, `rbata` | `manager/rbf/rbf_32/` + `manager/rbf/rbf_x86/`, `driver/rbf/ata_x86/` | RBF file manager + IDE/ATA PIO LBA28 block driver |
| `term`, `null`, `pipe`, `dd` | `tools/image/x86/desc_*.S` | Device descriptors (`/term`, `/null`, `/pipe`, `/dd`) |
| `sysgo`, `login`, `tsmon`, `q9sh` | `cmds/common/` + x86 entry code in `cmds/x86/` + `cmds/q9sh/q9sh.c` | Shared startup/session programs and interactive shell |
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
The local /term shell uses VGA mode 3 (80x25) and the scpc driver.
Use a PS/2 keyboard or enable firmware legacy USB keyboard support.
The driver expects translated set-1 scan codes and a US layout.
The startup script runs a second shell on /t0 (COM1 at 115200 8N1,
flow control disabled). The kernel boot diagnostics remain on COM1.

The BIOS loads the 16 KiB bootstrap and reads the rest from the same drive.
The bootstrap places Q9Boot at 2 MiB, the 2 MiB RBF disk at 0x210000 and
the module stream at 0x410000. The BIOS stage collects up to 256 E820 entries.
It merges adjacent usable regions and excludes firmware reservations,
nonvolatile memory and holes, even if records overlap or arrive out of
order. The 32-bit handoff carries up to 64 usable ranges from 1 MiB to
0xfffff000 (exclusive). RAM mapped above 4 GiB is unavailable. A contiguous
region from 1 to 16 MiB is required for startup. Q9Boot reserves memory
through the end of the stream. The RAM disk driver exposes the intervening disk
as /dd. Files created or changed during a session disappear on reboot.
The USB bootfile omits the ATA driver. No SATA mode changes are needed.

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

### Real-time clock

The x86 init module selects [rtcpc](../../../driver/rtc/pc_x86/README.md).
Use `date` to read UTC. As user 0.0, `setime YY MM DD hh mm ss` changes
the system and hardware clocks. The time persists across a reboot even
though files on the RAM disk do not.
