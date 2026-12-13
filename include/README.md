# Shared Q9 interfaces

[Deutsch](README_de.md)

Choose headers by the interface a module uses. The `_32.h` files describe
the 32-bit parameter-block ABI shared by x86 and ESP32. Both targets check
the fixed layouts at compile time. The module sync word differs by target.

| Header | Interface |
| --- | --- |
| [q9errno.h](q9errno.h) | Shared error numbers |
| [q9block_manager.h](q9block_manager.h) | Startup record for native block managers |
| [q9sound.h](q9sound.h) | Sound format, output selection and volume status codes |
| [q9selector.h](q9selector.h) | Numbered descriptor template tag for the parameter-block ABI |
| [q9module_32.h](q9module_32.h) | Module header, type, attributes, access and integrity fields |
| [q9io_32.h](q9io_32.h) | Device descriptors, device table, paths and process I/O |
| [q9fman_32.h](q9fman_32.h) | File manager dispatch entries and their order |
| [q9iosvc_32.h](q9iosvc_32.h) | Service numbers and two-byte-packed parameter blocks |
| [q9io_abi.h](q9io_abi.h) | Shared operation codes and fixed-width results |
| [q9driver.h](q9driver.h) | Driver instances, services and operations |
| [q9char.h](q9char.h) | Character driver startup, callbacks and lifetime |
| [q9block.h](q9block.h) | Binding a sector device to a driver instance |
| [q9scf_native.h](q9scf_native.h) | Native SCF file operations on ARM64 and RV64 |
| [q9scfdrv.h](q9scfdrv.h), [q9rbfdrv.h](q9rbfdrv.h) | 32-bit character and sector dispatch tables |

[IOMan](../ioman/README.md) describes which targets compile each implementation.
