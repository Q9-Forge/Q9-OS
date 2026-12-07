# Reines Q9-x86-Image (`tools/image/x86/`)

Baut und bootet ein zu 100 % aus eigenen Q9-Komponenten bestehendes 32-Bit-x86-System-Image in `qemu-system-i386` — **ohne Fremd- oder Referenz-Binaries**.

## Bestandteile (13 Q9-Module + `q9kernel.elf`)

| Komponente | Quelle | Rolle |
|---|---|---|
| `q9kernel.elf` | `kernel/kernel_x86/` (`release`) | Multiboot-x86-Q9-Kernel |
| `init` | `tools/image/x86/init.S` | Systemkonfiguration (`ioman`, `/term`, `sysgo`) |
| `ioman` | `ioman/ioman_x86/` | Q9-x86-I/O-Manager |
| `scf` | `manager/scf/scf_x86/` | Sequential Character File Manager |
| `sc16550` | `driver/scf/sc16550_x86/` | 16550-UART-Treiber (COM1 `0x3F8`, IRQ 4 + RX-Ringpuffer) |
| `null` | `driver/scf/null/null_x86/` | Null-Zeichentreiber |
| `term`, `n0` | `tools/image/x86/desc_{term,n0}.S` | Gerätedeskriptoren (`/term`, `/n0`) |
| `sysgo` | `cmds/x86/sysgo_x86.c` | Erster Benutzerprozess; startet `q9sh` |
| `q9sh` | `cmds/x86/q9sh_x86.c` | Interaktive Q9-Shell (Built-ins, Umleitung, `&`, externes Fork) |
| `echo`, `mdir`, `mfree`, `procs` | `cmds/x86/*_x86.c` | Eigenständige x86-Benutzerkommandos |

Alle x86-Module werden mit `clang --target=i386-unknown-none-elf -fpie -fvisibility=hidden -fno-jump-tables` übersetzt und per `llvm-readelf -r` auf **0 absolute Relokationen und 0 GOT-Einträge** geprüft.

## Verwendung

```sh
# Image bauen (q9kernel.elf, bootfile, bootfile.manifest)
sh tools/image/x86/mk_x86_image.sh /tmp/q9x86-image

# Interaktiv in QEMU booten (QEMU mit Strg-A X beenden)
sh tools/image/x86/run_x86_qemu.sh /tmp/q9x86-image

# Automatisierten QEMU-Smoke-Test ausführen (21 Prüfungen, mit Timeout)
sh tools/image/x86/test_x86_image.sh
```
