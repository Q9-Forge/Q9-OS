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
| [AHCI](block/ahci/README.md) | SATA controller operations in `ahci/common/` | `ahci/pc/` supplies PCI discovery, DMA and the Q9 module |
| ATA | Task-file protocol in `ata/common/` | `ata/x86/` supplies port I/O and the Q9 module |
| SD | SDHCI transfers in `sd/common/` | `sd/pi400/` supplies register access and firmware calls |
| Memory-backed | Sector access in `mapped/common/` | `mapped/x86/` supplies the module entry and `mapped/esp32/` commits flash writes |
| [QATA](block/qata/README.md) | Separate 68K implementation | `qata/` retains the QCC module and its tests |

Paths in the table are relative to `driver/block/`. Put helpers shared by
multiple families, such as GPT validation, in `block/common/`. Keep tests in
each family's `tests/` directory. Run the shared host tests from the repository
root with `sh manager/tests/run_shared_io_tests.sh`.

## Adding a driver

Register native modules in each applicable target build. For the 68K QCC
build, follow [the QATA example](block/qata/q9makefile). Provide `all`, `test`
and `clean` targets and register the driver in its parent's `SUBDIRS`. Register
a new driver class in [driver/q9makefile](q9makefile).
