# Reines Q9-x86-Image (`tools/image/x86/`)

Baut und bootet ein vollständig aus Q9-Komponenten bestehendes 32-Bit-x86-System mit einem Q9Boot-Modulstrom unter `/dd/q9boot` auf dem RBF-IDE-Laufwerk. QEMUs Multiboot-Lader liest diesen Strom und lädt das Kernel-Modul.

## Bestandteile (der Kernel-zuerst-Modulstrom liegt unter `/dd/q9boot`)

| Komponente | Quelle | Rolle |
|---|---|---|
| `kernel` | `kernel/kernel_x86/kernel.mod`, zuerst in `q9boot` | Dateiabbild wird bei 1 MiB geprüft und geladen; BSS wird separat reserviert und beim Einstieg gelöscht |
| `platform` | `kernel/kernel_x86/platform.S` | x86-PIC/PIT-Plattformfunktionen als Q9-Systemmodul |
| `/dd/q9boot` | `kernel.mod` + 14 Boot-Module | Ungepaddete, kernel-zuerst-Verkettung von Q9-Modulen wie bei den anderen Ports |
| `q9boot.elf` | `kernel/kernel_x86/q9boot/` | QEMU-Multiboot-Lader; erhält den Modulstrom `/dd/q9boot` vom Startskript, prüft die Module, erstellt die freie RAM-Karte und startet den Kernel |
| `q9kernel.elf` | `kernel/kernel_x86/` (`release`) | Link-Abbild zur Erzeugung des flachen Q9-`kernel`-Moduls |
| `init` | `tools/image/common/init.S` | Systemkonfiguration (`ioman`, `/term`, `/dd`, `sysgo`) |
| `ioman` | `ioman/ioman_common/` + `ioman/ioman_x86/` | Gemeinsamer IOMan-Kern mit x86-Einstiegscode |
| `scf`, `sc16550`, `null` | `manager/scf/scf_common/` + `manager/scf/scf_x86/`, `driver/scf/` | SCF-Dateimanager + COM1-16550-UART + Null-Treiber |
| `pipeman` | `manager/pipe/pipe_common/` + `manager/pipe/pipe_x86/` | Pipe-Dateimanager (`/pipe` anonyme & benannte FIFOs) |
| `rbf`, `rbata` | `manager/rbf/rbf_common/` + `manager/rbf/rbf_x86/`, `driver/block/ata/x86/` | RBF-Dateimanager + IDE/ATA-PIO-LBA28-Blocktreiber |
| `term`, `null`, `pipe`, `dd` | `tools/image/common/desc_*.S` | Gerätedeskriptoren (`/term`, `/null`, `/pipe`, `/dd`) |
| `sysgo`, `login`, `tsmon`, `q9sh` | `cmds/common/` + x86-Einstieg in `cmds/x86/` + `cmds/q9sh/q9sh.c` | Gemeinsame Start-/Sitzungsprogramme und interaktive Shell |
| `echo`, `mdir`, `mfree`, `procs` | `Q9-Tools/SYSTEM/` | Systemkommandos mit gemeinsamer Q9-Laufzeit |
| `dir`, `list`, `copy`, `del`, `makdir` | `Q9-Tools/SYSTEM/` | RBF-Datei- und Verzeichniskommandos mit gemeinsamer Q9-Laufzeit |
| `disk.img` (`/dd/q9boot`, `/dd/CMDS/`, `/dd/SYS/`) | `tools/image/x86/mk_rbf_disk.py` | 2-MiB-Q9-RBF-IDE-Disk-Image mit Modulstrom im Wurzelverzeichnis |

Alle x86-Module werden mit `clang --target=i386-unknown-none-elf -fpie -fvisibility=hidden -fno-jump-tables` übersetzt und per `llvm-readelf -r` auf **0 absolute Relokationen und 0 GOT-Einträge** geprüft.

## Verwendung

```sh
# Image bauen (q9boot, q9boot.elf, bootfile, disk.img, bootfile.manifest)
sh tools/image/x86/mk_x86_image.sh /tmp/q9x86-image

# Interaktiv in QEMU mit IDE-RBF-Disk booten (QEMU mit Strg-A X beenden)
sh tools/image/x86/run_x86_qemu.sh /tmp/q9x86-image

# Automatisierten QEMU-Smoke-Test ausführen (42 Prüfungen, mit Timeout)
sh tools/image/x86/test_x86_image.sh
```
