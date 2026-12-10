# driver

Device drivers of the Q9 system, one directory per file manager
(`rbf/`, `scf/`, ...) and below it one directory per driver.

German version: [README_de.md](README_de.md)

| Directory | Drivers |
|---|---|
| `rbf/` | `qata` – ATA/CompactFlash |
| `scf/` | `sc68681` (68681 DUART, console), `null` (pipes, /nil) |

USB host, class-driver, and Q9 I/O hierarchy design: [usb/README.md](usb/README.md).

## Adding a driver

1. Create `driver/<file manager>/<driver>/` with the sources and a
   `q9makefile` with the targets `all`, `test` and `clean` (see
   `rbf/qata/q9makefile`).
2. Add the directory name to `SUBDIRS` in
   `driver/<file manager>/q9makefile`.
3. A new file manager directory is added to `SUBDIRS` in
   `driver/q9makefile`.

`qmake` in `driver/` then builds every driver, `qmake test` runs all
driver tests.
