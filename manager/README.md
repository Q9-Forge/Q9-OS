# manager

German version: [README_de.md](README_de.md)

File managers of the Q9-System, one directory per manager. CPU-specific parts follow the
pattern of the other components (`<name>_68k/`, later `<name>_common/` for shared parts).

| Directory | Module | State |
|---|---|---|
| [`pipe/`](pipe/README.md) | `pipeman` | 68k, in C; emulator test green |
| [`rbf/`](rbf/README.md) | `rbf` | 68k, in C; disk files |
| [`scf/`](scf/README.md) | `scf` | 68k, in C; terminals |
| [`tests/`](tests/run_io_chain_test.sh) | | emulator test of rbf, scf and the SCF drivers |

The null driver of pipes and `/nil` is in [`../driver/scf/null`](../driver/scf/null/README.md).
