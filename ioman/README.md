# Q9-IOMan

I/O manager of the Q9 system (module name `ioman`). It keeps the path table, maps names by
their prefix to a backend (`/dd/…` → backend for `/dd`) and passes the path operations on to
that backend. Names that no backend claims go to the device of the same name: the manager
binds device descriptor, file manager and driver and passes the path services on to the file
manager.

German version: [README_de.md](README_de.md)

| Folder | Contents |
|---|---|
| [core/](core/) | Path table and backend registry for ARM64, RV64 and 68K. Both modern interfaces share the helpers in `paths.h`. |
| [native/](native/README.md) | Native request handling for ARM64 and RV64 |
| [paramblock/](paramblock/README.md) | Parameter-block requests and device management for x86 and ESP32 |
| [ioman_68k/](ioman_68k/) | 68K register frame, module entry and device layer |
| `tests/` | host tests: `test_q9ioman.c` (core and frame), `test_q9ioman_68k_device.c` (device layer, 92 checks); emulator test `q9ioman_68k_emutest.a` with its check list `q9ioman_68k_emutest.py` (92 checks) |
| `docs/` | [kernel interface](docs/kernel_interface.md), [device layer](docs/device_layer.md), [status and open items](docs/status.md) |

Run `manager/tests/run_shared_io_tests.sh` from the repository root to test
path tables, SCF streams, RBF volumes and pipes under ASan and UBSan.

Managers that only need a final close can set `Q9_PD_LAST_CLOSE` on open
in the service block ABI. IOMan then updates references without taking
the path operation lock. This lets a shell restore its own redirected
paths while an inherited SCF reader waits for input. The final close
still acquires the lock. Managers with per-reference callbacks retain
the original behavior.

A parameter-block file manager can set `Q9_PD_DEVICE_READ` on open to
queue Read and ReadLn on the device lock. Writes still take the path
lock. A reader must save its caller ID before waiting because another
operation may update the path during that wait. Process exit releases
device locks as well as path locks. A manager may register an input
status in `input_status` and return `Q9_FM_MORE` to retain the device
lock between successful calls. Native character managers use the
`Q9A_IO_MORE` result bit. These are internal to the I/O chain.

### Files in `ioman_68k/`

| File | Contents |
|---|---|
| `q9ioman_68k.c/.h` | read/write the register frame, decode the services, pass them to the core |
| `q9ioman_68k_entry.a` | module entry, all service entries, process path number ↔ system path number |
| `q9ioman_68k_target.c/.h` | dispatcher: attach/detach, open/create (backend or device), path services |
| `q9ioman_68k_module.c/.h` | check and decode device descriptor, driver and file manager |
| `q9ioman_68k_bind.c/.h` | bind a device: link and check three modules, undo everything on failure |
| `q9ioman_68k_devtab.c/.h` | device table with `Q$Attach`/`Q$Detach`, static storage, driver init/term |
| `q9ioman_68k_pathdesc.c/.h` | paths through a file manager: path descriptor, path list of the device, forwarding |
| `q9ioman_68k_kernel.h/.a` | kernel adapters (link, unlink, memory, driver and file manager calls) |
| `q9ioman_68k_runtime.a` | runtime helper of the C compiler (32-bit multiplication) |
| `q9ioman_68k_test.c`, `q9ioman_68k_testsvc.a` | test build only: backend `/q9t` and test services `$75`–`$77` |

## Build

```sh
make test                                          # host tests with the host compiler
make module Q9_SDK=/path/to/Q9SDK                 # 68k module build/ioman with QCC
make clean; make module Q9_TEST_BACKEND=1 Q9_SDK=… # test module (never ship it)
```

The module chain is `qcpp → qcir → qir68k → qr68k → ql68k` (code generation with
`-peephole`). The module is a system module (type 12, attributes re-entrant and system
state). Branches between the files are 16 bits wide, so the link order in the Makefile is
fixed.

## Status

Done and tested:

- path table with open, create, operation and close; backend registry with prefix routing;
  access mode check (`Q9_ERR_BMODE`)
- 68k entry for all services `Q$Create` … `Q$Close` and for `Q$Attach` and `Q$Detach`;
  programs see their process path numbers 0–31
- device descriptor, driver and file manager are linked and checked (table position from
  the module header, every offset against the module size)
- device table: the first attach calls the driver init, further ones count users, the last
  detach calls the driver term; failures are undone completely
- paths through a file manager (system paths 33–62): path descriptor with the options of the
  descriptor, chained into the path list of the device, all path services forwarded
- emulator (68k kernel, both variants): 92/92 checks, among them the console through an
  existing SCF file manager, reading a file from `/dd` through RBF, closing open paths at
  process exit, two processes on `/dd` at the same time, and the name, seek and status
  services on a file of its own (make directory, create, delete, change directory,
  `Q$SGetSt` on its system path number) and I/O calls from system state on system path
  numbers

The emulator test runs as the first program (`sysgo`) of a throw-away boot image together
with the test module (`Q9_TEST_BACKEND=1`). `kernel/kernel_68k/tools/ioman_emu_test.sh` builds
the kernel and the test module, assembles the image, runs it and checks the console log with
`tests/q9ioman_68k_emutest.py`.

Open items and design questions: [docs/status.md](docs/status.md).
