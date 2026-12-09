# Reines Q9-x86-Image (`tools/image/x86/`)

Baut und bootet ein zu 100 % aus eigenen Q9-Komponenten bestehendes 32-Bit-x86-System-Image (Multiboot-Q9Boot-Lader + geprüftes Q9-Kernel-/Modul-Bundle + RBF-IDE-Disk-Image) in `qemu-system-i386` — **ohne Fremd- oder Referenz-Binaries**.

## Bestandteile (Q9Boot lädt das `kernel`-Modul und 14 weitere Module aus `q9bundle`, plus RBF `disk.img`)

| Komponente | Quelle | Rolle |
|---|---|---|
| `kernel` | `kernel/kernel_x86/kernel.mod`, zuerst in `q9bundle` | Dateiabbild wird geprüft und geladen; BSS wird separat reserviert und beim Einstieg gelöscht |
| `platform` | `kernel/kernel_x86/platform.S` | x86-PIC/PIT-Plattformfunktionen als Q9-Systemmodul |
| `/dd/SYS/q9boot.elf` | `kernel/kernel_x86/q9boot/`, im `disk.img` gespeichert | Multiboot-Lader; prüft Bundle und RAM-Karte, lädt das Kernel-Modul bei 1 MiB und übergibt die Steuerung |
| `/dd/SYS/q9bundle` | `kernel.mod` + 14 Boot-Module, im `disk.img` gespeichert | Kernel-Modul und Start-Modulstrom für Q9Boot |
| `q9kernel.elf` | `kernel/kernel_x86/` (`release`) | Link-Abbild zur Erzeugung des flachen Q9-`kernel`-Moduls |
| `init` | `tools/image/x86/init.S` | Systemkonfiguration (`ioman`, `/term`, `/dd`, `sysgo`) |
| `ioman` | `ioman/ioman_common/` + `ioman/ioman_x86/` | Gemeinsamer IOMan-Kern mit x86-Einstiegscode |
| `scf`, `sc16550`, `null` | `manager/scf/scf_common/` + `manager/scf/scf_x86/`, `driver/scf/` | SCF-Dateimanager + COM1-16550-UART + Null-Treiber |
| `pipeman` | `manager/pipe/pipe_32/` + `manager/pipe/pipe_x86/` | Pipe-Dateimanager (`/pipe` anonyme & benannte FIFOs) |
| `rbf`, `rbata` | `manager/rbf/rbf_32/` + `manager/rbf/rbf_x86/`, `driver/rbf/ata_x86/` | RBF-Dateimanager + IDE/ATA-PIO-LBA28-Blocktreiber |
| `term`, `null`, `pipe`, `dd` | `tools/image/x86/desc_*.S` | Gerätedeskriptoren (`/term`, `/null`, `/pipe`, `/dd`) |
| `sysgo`, `login`, `tsmon`, `q9sh` | `cmds/common/` + x86-Einstieg in `cmds/x86/` + `cmds/q9sh/q9sh.c` | Gemeinsame Start-/Sitzungsprogramme und interaktive Shell |
| `echo`, `mdir`, `mfree`, `procs` | `Q9-Tools/SYSTEM/` | Systemkommandos mit gemeinsamer Q9-Laufzeit |
| `dir`, `list`, `copy`, `del`, `makdir` | `Q9-Tools/SYSTEM/` | RBF-Datei- und Verzeichniskommandos mit gemeinsamer Q9-Laufzeit |
| `disk.img` (`/dd/CMDS/`, `/dd/SYS/`) | `tools/image/x86/mk_rbf_disk.py` | 2-MiB-Q9-RBF-IDE-Disk-Image; `/dd/SYS/q9boot.elf` und `/dd/SYS/q9bundle` liegen neben den Startdateien |

Alle x86-Module werden mit `clang --target=i386-unknown-none-elf -fpie -fvisibility=hidden -fno-jump-tables` übersetzt und per `llvm-readelf -r` auf **0 absolute Relokationen und 0 GOT-Einträge** geprüft.

## Verwendung

```sh
# Image bauen (q9boot.elf, q9bundle, bootfile, disk.img, bootfile.manifest)
sh tools/image/x86/mk_x86_image.sh /tmp/q9x86-image

# Interaktiv in QEMU mit IDE-RBF-Disk booten (QEMU mit Strg-A X beenden)
sh tools/image/x86/run_x86_qemu.sh /tmp/q9x86-image

# Automatisierten QEMU-Smoke-Test ausführen (42 Prüfungen, mit Timeout)
sh tools/image/x86/test_x86_image.sh
```
