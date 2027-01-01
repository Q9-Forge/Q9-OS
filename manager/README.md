# Q9 file managers

[German version](README_de.md)

Each directory contains one family of file managers. IOMan routes path
operations to a manager, which implements them using the selected device
driver. For example, FATFM interprets FAT32 directories and file data, while
the [block driver](../driver/block/) reads and writes sectors.

| Directory | Module | Responsibility |
| --- | --- | --- |
| [dhf/](dhf/dhfmgr.c) | `dhfmgr` | Host files through the [DHF device](../driver/remote/dhf/) |
| [fatfm/](fatfm/README.md) | `fatfm` | FAT32 volumes on SD and SATA |
| [pipe/](pipe/README.md) | `pipeman` | Pipes between processes |
| [q9wm/](q9wm/README.md) | `q9wm` | Bitmap windows of the graphics device (planned) |
| [rbf/](rbf/README.md) | `rbf` | Random Block File volumes |
| [rfm/](rfm/README.md) | `rfm` | Remote files over DriveWire |
| [scf/](scf/README.md) | `scf` | Character streams and terminal options |
| [sound/](sound/README.md) | `sndfm` | Audio streams and mixer controls for `/snd` |

Keep shared code, target bindings and manager-specific tests together in
the manager's directory. Device access belongs in [driver/](../driver/README.md).
The [68K build](q9makefile) lists the managers built by QCC. The other ports
select modules in their platform builds.

The [Bluetooth host design](bluetooth/README.md) describes how a controller
would bind through IOMan and how BLE HID reports enter the shared input queue.

Run `sh manager/tests/run_shared_io_tests.sh` from the repository root for
shared host tests. The [68K integration test](tests/run_io_chain_test.sh)
exercises RBF, SCF and the character drivers in an emulator.
