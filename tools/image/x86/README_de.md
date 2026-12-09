# Reines Q9-x86-Image (`tools/image/x86/`)

Baut und bootet ein zu 100 % aus eigenen Q9-Komponenten bestehendes 32-Bit-x86-System-Image (Multiboot-Kernel + Bootfile + RBF-IDE-Disk-Image) in `qemu-system-i386` — **ohne Fremd- oder Referenz-Binaries**.

## Bestandteile (23 Bootfile-Q9-Module + `q9kernel.elf` + RBF `disk.img`)

| Komponente | Quelle | Rolle |
|---|---|---|
| `q9kernel.elf` | `kernel/kernel_x86/` (`release`) | Multiboot-x86-Q9-Kernel |
| `init` | `tools/image/x86/init.S` | Systemkonfiguration (`ioman`, `/term`, `/dd`, `sysgo`) |
| `ioman` | `ioman/ioman_common/` + `ioman/ioman_x86/` | Gemeinsamer IOMan-Kern mit x86-Einstiegscode |
| `scf`, `sc16550`, `null` | `manager/scf/scf_common/` + `manager/scf/scf_x86/`, `driver/scf/` | SCF-Dateimanager + COM1-16550-UART + Null-Treiber |
| `pipeman` | `manager/pipe/pipe_32/` + `manager/pipe/pipe_x86/` | Pipe-Dateimanager (`/pipe` anonyme & benannte FIFOs) |
| `rbf`, `ata` | `manager/rbf/rbf_32/` + `manager/rbf/rbf_x86/`, `driver/rbf/` | RBF-Dateimanager + IDE/ATA-PIO-LBA28-Blocktreiber |
| `term`, `null`, `pipe`, `dd` | `tools/image/x86/desc_*.S` | Gerätedeskriptoren (`/term`, `/null`, `/pipe`, `/dd`) |
| `sysgo`, `q9sh` | `cmds/x86/`-Laufzeit + gemeinsame `cmds/q9sh/q9sh.c` | Erster Prozess + interaktive Q9-Shell (Pipes, `chd`, `Q$Load`) |
| `echo`, `mdir`, `mfree`, `procs` | `cmds/x86/` | Systemkommandos |
| `dir`, `list`, `copy`, `del`, `makdir` | `cmds/x86/` | RBF-Datei- und Verzeichniskommandos |
| `disk.img` (`/dd/CMDS/`, `/dd/SYS/`) | `tools/image/x86/mk_rbf_disk.py` | 2-MiB-Q9-RBF-IDE-Disk-Image (`hello`, `ident`, `date`, `tmode`, `login`, `tsmon`, `startup`, `password`, `motd`) |

Alle x86-Module werden mit `clang --target=i386-unknown-none-elf -fpie -fvisibility=hidden -fno-jump-tables` übersetzt und per `llvm-readelf -r` auf **0 absolute Relokationen und 0 GOT-Einträge** geprüft.

## Verwendung

```sh
# Image bauen (q9kernel.elf, bootfile, disk.img, bootfile.manifest)
sh tools/image/x86/mk_x86_image.sh /tmp/q9x86-image

# Interaktiv in QEMU mit IDE-RBF-Disk booten (QEMU mit Strg-A X beenden)
sh tools/image/x86/run_x86_qemu.sh /tmp/q9x86-image

# Automatisierten QEMU-Smoke-Test ausführen (42 Prüfungen, mit Timeout)
sh tools/image/x86/test_x86_image.sh
```
