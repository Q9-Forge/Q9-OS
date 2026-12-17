# kernel_68k

Q9-Kernel für den 68k (Modulname `q9kernel`, Systemmodul). C-Quellen `q9m68k_*.c/.h` und der
Assemblerteil `q9m68k_entry.a` (Modulkopf, Trap-Dispatcher, Diensteinsprünge, Exception- und
Interrupt-Handler, Prozesswechsel).

Englische Hauptfassung: [README.md](README.md)

| Ordner / Datei | Inhalt |
|---|---|
| `q9m68k_*.c/.h`, `q9m68k_entry.a` | Kernelquellen |
| `build.sh` | Bau mit QCC (Standard) oder mit der Werkzeugkette xcc/r68/l68 unter Wine (`Q9M_TOOLCHAIN=mw`) |
| `q9m68k_qccrt.a` | Laufzeit-Stub für den QCC-Bau (`_os_write`) |
| `install.sh` | installiert die gebauten Module (siehe unten) |
| `tests/` | Hosttests `test_q9m68k_*.c` (30 Reihen) und `run_hosttests.sh` |
| `tests/modules/` | Testprogramme und -module für den Emulator (28, Assembler) |
| `tools/` | Bauprüfungen, Bootdatei, Emulator-Regression, Trace- und Debug-Werkzeuge |
| `docs/` | [Speicherbelegung](docs/KERNEL_MEMORY_MAP_de.md), [Prozessdeskriptor](docs/KERNEL_PROCDESC_de.md), [Q$SetSys-Variablen](docs/KERNEL_SETSYS_VARS_de.md), [I/O-Manager-Vertrag](docs/KERNEL_IOMAN_CONTRACT_de.md), [Debug-Konzept](docs/DEBUG_CONCEPT_de.md), [Sperrliste](docs/REFERENCE_BLOCKLIST_de.md), [QCC-Bau](docs/QCC_BUILD_STATUS_de.md) |

## Bauen

```sh
./build.sh [Ausgabeverzeichnis]        # Standard: ./build, mit QCC aus dem SDK
Q9M_KERNEL_VARIANT=atomic ./build.sh   # Kernel ohne Debug-Code und Testprozesse
Q9M_TOOLCHAIN=mw ./build.sh            # mit der Referenz-Werkzeugkette unter Wine (MWOS)
```

| Variable | Bedeutung |
|---|---|
| `Q9M_KERNEL_VARIANT` | `development` (Standard) oder `atomic` |
| `Q9M_CPU_TYPE` | `68000` (Standard), `68010`, `68020`, `68030`, `68040`, `68060`, `CPU32` |
| `Q9M_ENABLE_MMU`, `Q9M_ENABLE_FPU` | `auto` (Standard), `0`, `1` |
| `Q9M_MMU_MODE` | `flat` (Standard) oder `hardware` |
| `Q9M_BOOT` | `test` (Testprozess A) oder `sysgo` (echter Startprozess) |
| `Q9M_TRACEBOOT` | `1` = Trace der Dienstaufrufe ab dem Start (development-Kernel) |
| `Q9M_SRCDEBUG` | `"datei.c ..."`: diese Dateien mit `-g` übersetzen und Zeilenkarten schreiben |
| `Q9M_SYMBOL_BASE` | Ladeadresse für die `.lines`-Karten von `Q9M_SRCDEBUG` (Standard `0x7100`) |
| `Q9M_TOOLCHAIN` | `qcc` (Standard: QCC aus dem SDK) oder `mw` (Referenz-Werkzeugkette unter Wine) |
| `MWOS` | Installation der Referenz-Werkzeugkette (`Q9M_TOOLCHAIN=mw`) |
| `Q9M_QCC_CPU` | nur `qcc`: CPU der Codeerzeugung, ab `68020` (Standard `Q9M_CPU_TYPE` ab `68020`, sonst `68030`) |
| `Q9CMDS` | nur `qcc`: Verzeichnis von `qcpp qcir qir68k qo68k qr68k ql68k` (Standard `$Q9SDK/DEVTOOLS/MACOS_ARM64/BIN`) |

Mit `Q9M_TOOLCHAIN=qcc` ist der Kernel rund 200 KB statt 75 KB groß. Aufrufe zwischen den
C-Dateien sind deshalb `bsr.l` (`qir68k -cpu`, `qr68k -m<n>`), der Code braucht also einen 68020
oder neuer; die C-Defines richten sich weiter nach `Q9M_CPU_TYPE`. `q9m68k_qccrt.a` liefert
`_os_write` für den Laufzeitteil von QCC, und eine Datei ohne Inhalt in der gewählten Variante
(`q9m68k_dbg.c` im atomic-Kernel) entfällt. Die Link-Map `q9m68k_debug.map` kommt von
`ql68k -s=`; `Q9M_SRCDEBUG` übersetzt die genannten Dateien mit Zeileninformation (`qcpp -lines`)
und teilt `ql68k -g` in je eine `.lines`-Karte pro Datei auf. Stand und Tests: [QCC-Baustatus](docs/QCC_BUILD_STATUS_de.md).

Vor dem Übersetzen prüft der Bau die Quellen: kein `bsr` aus `q9m68k_entry.a` auf eine C-Funktion
(`Q9M_FARCALL`), keine überlappenden Kernelzellen oder Deskriptorfelder, jede `Q$SetSys`-Variable
eingeordnet, und die erzeugten Tabellen in `docs/` aktuell. Der Bau beginnt mit einem leeren
Ausgabeverzeichnis und durchsucht jede Werkzeugausgabe nach Fehlern.

## Installieren

`./install.sh [Bauverzeichnis]` kopiert Systemmodule (`q9kernel`) nach `<Wurzel>/CMDS/BOOTOBJS` und
Programme (`trace`) nach `<Wurzel>/CMDS`; die Testmodule kommen immer nach `<Repo>/build/68k/TESTS`.
`<Wurzel>` ist `Q9_INSTALL_ROOT`, sonst `$Q9SDK/Q9/68k`, sonst `<Repo>/build/68k` (mit Warnung).

## Tests

```sh
CC=gcc tests/run_hosttests.sh          # Hosttests (30 Reihen)
tools/kernel_regress.sh --quick        # nur Hosttests
tools/kernel_regress.sh                # volle Regression mit dem Emulator (beide Varianten)
```

Die volle Regression baut den Kernel, setzt aus einer Referenz-Bootdatei Wegwerfabbilder zusammen
und lässt sie im Emulator laufen: Login-Test mit allen Testprogrammen (`tools/login_shell_test.sh`),
Lang- und Parallelläufe mit Speicher- und Ressourcenbilanz (`tools/leak_test.sh`),
Interrupt-Injektion mit 1-ms-Takt, der eigene I/O-Manager dieses Repositorys
(`tools/ioman_emu_test.sh` mit der Testfassung, `tools/ioman_login_test.sh`: der Login-Test mit dem
echten Bau) und die Sondentests (Startkette, Managerpfad, Trace, beschädigte
Bootmodule). Sie braucht den Emulator (`FLUX`), eine Referenz-Bootdatei (`REFBOOT`), das os9-Werkzeug
für Abbilder und expect. Master-Abbilder werden nie angefasst.

Die Kompatibilität zum vorherigen Kernel wurde Modul für Modul geprüft: beide Varianten bauen Module,
die byteweise gleich sind, bis auf gleich lange Textänderungen (englische Meldungen, `Q$`-Namen).

## Offene Punkte

- **Bewusst nicht übernommen:** die nie gemergten Trace-Hilfen des vorherigen Repositorys
  (`q9trace_desc.c/.h`, ein Trace-Kommando in C, `q9kernel_offsets.h`); sie sind durch
  `tests/modules/trace.a`, `tools/q9trace_decode.py` und die Belegungsprüfungen im Bau ersetzt.
- **Nicht übernommen:** `mbr.c`, `q9ident.c`, `q9moduleheader.c/.h/.a` mit Test, `q9sysglob.a`
  (nicht im Bau).
- **Aus Kompatibilitätsgründen beibehaltene Namen:** Modulname `q9kernel`; die Systemglobal-Namen
  `Q9_D_*`; das Erweiterungsmodul `tests/modules/os9p2.a` behält seinen Modulnamen, weil er zur
  Erweiterungsliste vorhandener Init-Module passen muss.
- **Textänderungen:** einige Ausgaben des Kernels und der Testprogramme sind jetzt englisch (z. B.
  „Hello from Q9-OS“, die Meldungen und Namen `Q$...` von `trace`); Skripte außerhalb dieses Ordners,
  die nach den alten Texten suchen, müssen angepasst werden.
- **Kandidaten für `core/`** (Teile mit x86-Gegenstück; wird gemeinsam entschieden, bis dahin
  bleiben sie hier):

| 68k-Teil | Aufgabe | x86-Gegenstück |
|---|---|---|
| `arena` | Systemspeicher, Freiliste | `q9k_arena` |
| `sysmem`, `mem` | `Q$SRqMem`/`Q$SRtMem`, Prozessspeicher | `q9k_arena`, `q9k_svc` |
| `alarm` | Alarme | `q9k_alarm` |
| `event` | Ereignisse | `q9k_event` |
| `sema` | Semaphore | `q9k_sema` |
| `sched`, `procsleep` | Warteschlangen, Schlafen, Wecken | `q9k_sched` |
| `moddir`, `modsearch` | Modulverzeichnis, Suche | `q9k_moddir`, `q9k_mdnode` |
| `modcheck` | Modulkopf und CRC | `q9x86_modcheck` |
| `initext` | Init-Modul, Erweiterungsmodule | `q9k_initmod` |
| `procapi`, `procend`, `nproc`, `chain` | Fork, Exit, Wait, Chain | `q9k_proc`, `q9k_task`, `q9k_load` |
| `debug`, `trace`, `ringbuf` | Diagnoseausgabe | `q9k_debug`, `q9k_fmt` |
