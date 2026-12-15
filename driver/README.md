# Q9 device drivers

[German version](README_de.md)

Group drivers by the service they provide. A disk presents sectors to its
consumers. RBF and FATFM interpret the contents of those sectors. Keep disk
drivers in [block/](block/) even when only one file manager currently uses them.

| Directory | Responsibility |
| --- | --- |
| [block/](block/) | Disk, flash and memory-backed storage |
| [scf/](scf/) | Character devices, including serial ports and consoles |
| [video/](video/) | Display output and window management |
| [sound/](sound/) | Audio output |
| [usb/](usb/README.md) | USB hosts and device classes |
| [remote/](remote/) | Remote devices |
| [rtc/](rtc/), [timer/](timer/) | Real-time clocks and timers |
| [system/](system/) | Platform services |

## Block drivers

| Family | Shared code | Target code |
| --- | --- | --- |
| [AHCI](block/ahci/README.md) | [SATA](block/ahci/ahci.c), [Q9](block/ahci/rbahci.c) | [PCI, DMA](../kernel/ports/x86/port/ahci_host.h) |
| ATA | [PIO](block/ata/pio.h), [Q9](block/ata/ata.c) | [Port I/O](../kernel/ports/x86/port/ata_bus.h) |
| SD | SDHCI transfers in `sd/common/` | `sd/bcm/` shares firmware and register access. `sd/pi400/` and `sd/pi_zero/` supply board setup |
| RAM, Flash | [mapped.c](block/mapped/mapped.c) | [ESP32 Flash](../kernel/ports/esp32/ramflash.c) |
| [QATA](block/qata/README.md) | Separate 68K implementation | `qata/` retains the QCC module and its tests |

Paths in the table are relative to `driver/block/`. Put helpers shared by
multiple families, such as GPT validation, in `block/common/`. Keep tests in
each family's `tests/` directory. Run the shared host tests from the repository
root with `sh manager/tests/run_shared_io_tests.sh`.

## Shared driver code

- [SC16550](scf/sc16550/README.md) uses one C source on RV64 and x86.
  The [PC binding](../kernel/ports/x86/port/uart_bus.h) handles port access
  and interrupt routing. The [SCF adapter](../manager/scf/scf_common/char_adapter.c)
  bridges the [character interface](../include/q9char.h) to the 32-bit ABI
  for SC16550, the ESP32 UART and the null driver.
- ATA and memory-backed disks share [sector operations](block/common/sector.h).
  The [32-bit adapter](block/common/block_adapter.c) tracks users separately
  for each unit. The [x86 build](../tools/image/x86/build_block.sh) uses one
  module entry for ATA, RAM and AHCI.
- [WINMAN](video/winman/defaults.h) defines overlapping and grid layouts.
  The [framebuffer renderer](video/common/window_display.h) handles the
  shared display operations.

## Adding a driver

Register native modules in each applicable target build. For the 68K QCC
build, follow [the QATA example](block/qata/q9makefile). Provide `all`, `test`
and `clean` targets and register the driver in its parent's `SUBDIRS`. Register
a new driver class in [driver/q9makefile](q9makefile).
