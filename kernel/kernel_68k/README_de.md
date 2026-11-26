# kernel_68k

Q9-Kernel für den 68k (Modulname `q9kernel`, Systemmodul). C-Quellen `q9m68k_*.c/.h` und der
Assemblerteil `q9m68k_entry.a` (Modulkopf, Trap-Dispatcher, Diensteinsprünge, Exception- und
Interrupt-Handler, Prozesswechsel).

Englische Originalfassung: [README.md](README.md)

| Ordner / Datei | Inhalt |
|---|---|
| `q9m68k_*.c/.h`, `q9m68k_entry.a` | Kernelquellen |
| `build.sh` | Bau mit der Werkzeugkette xcc/r68/l68 (Wine für r68/l68) |
| `install.sh` | installiert die gebauten Module (siehe unten) |
| `tests/` | Hosttests `test_q9m68k_*.c` (30 Reihen) und `run_hosttests.sh` |
| `tests/modules/` | Testprogramme und -module für den Emulator (28, Assembler) |
| `tools/` | Bauprüfungen, Bootdatei, Emulator-Regression, Trace- und Debug-Werkzeuge |
| `docs/` | [Speicherbelegung](docs/KERNEL_MEMORY_MAP_de.md), [Prozessdeskriptor](docs/KERNEL_PROCESS_DESCRIPTOR_de.md), [Q$SetSys-Variablen](docs/KERNEL_SETSYS_VARIABLES_de.md), [I/O-Manager-Vertrag](docs/KERNEL_IOMAN_CONTRACT_de.md), [Debug-Konzept](docs/DEBUG_CONCEPT_de.md) |

## Bauen

```sh
./build.sh [Ausgabeverzeichnis]        # Standard: ./build
Q9M_KERNEL_VARIANT=atomic ./build.sh   # Kernel ohne Debug-Code und Testprozesse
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
| `MWOS` | Installation der Werkzeugkette |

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
(`tools/ioman_emu_test.sh`) und die Sondentests (Startkette, Managerpfad, Trace, beschädigte
Bootmodule). Sie braucht den Emulator (`FLUX`), eine Referenz-Bootdatei (`REFBOOT`), das os9-Werkzeug
für Abbilder und expect. Master-Abbilder werden nie angefasst.

Die Kompatibilität zum vorherigen Kernel wurde Modul für Modul geprüft: beide Varianten bauen Module,
die byteweise gleich sind, bis auf gleich lange Textänderungen (englische Meldungen, `Q$`-Namen).

## Offene Punkte

- **Bewusst nicht übernommen:** die nie gemergten Trace-Hilfen des vorherigen Repositorys
  (`q9trace_desc.c/.h`, ein Trace-Kommando in C, `q9kernel_offsets.h`); sie sind durch
  `tests/modules/trace.a`, `tools/q9trace_decode.py` und die Belegungsprüfungen im Bau ersetzt.
- **Seltener Hänger mit 1-ms-Takt:** der Login-Test unter Interrupt-Injektion hängt in etwa einem
  von sechs Läufen in einem Abfang-Testprogramm (`icptrte`, `icptsleep`: ein Signal trifft ein,
  während die Abfangroutine noch läuft). Tritt auch mit dem vorherigen Kernel auf; noch nicht gefunden.
- **Nicht übernommen:** `mbr.c`, `q9ident.c`, `q9moduleheader.c/.h/.a` mit Test, `q9sysglob.a`
  (nicht im Bau).
- **Aus Kompatibilitätsgründen beibehaltene Namen:** Modulname `q9kernel`; die Systemglobal-Namen
  `Q9_D_*`; das Erweiterungsmodul `tests/modules/os9p2.a` behält seinen Modulnamen, weil er zur
  Erweiterungsliste vorhandener Init-Module passen muss.
- **Textänderungen:** einige Ausgaben des Kernels und der Testprogramme sind jetzt englisch (z. B.
  „Hello from Q9-OS“, die Meldungen und Namen `Q$...` von `trace`); Skripte außerhalb dieses Ordners,
  die nach den alten Texten suchen, müssen angepasst werden.
- **Kandidaten für `kernel_common/`** (Teile mit x86-Gegenstück; wird gemeinsam entschieden, bis dahin
  bleiben sie hier):

| 68k-Teil | Aufgabe | x86-Gegenstück |
|---|---|---|
| `arena` | Systemspeicher, Freiliste | `q9x86_arena` |
| `sysmem`, `mem` | `Q$SRqMem`/`Q$SRtMem`, Prozessspeicher | `q9x86_arena`, `q9x86_svc` |
| `alarm` | Alarme | `q9x86_alarm` |
| `event` | Ereignisse | `q9x86_event` |
| `sema` | Semaphore | `q9x86_sema` |
| `sched`, `procsleep` | Warteschlangen, Schlafen, Wecken | `q9x86_sched` |
| `moddir`, `modsearch` | Modulverzeichnis, Suche | `q9x86_moddir`, `q9x86_mdnode` |
| `modcheck` | Modulkopf und CRC | `q9x86_modcheck` |
| `initext` | Init-Modul, Erweiterungsmodule | `q9x86_initmod` |
| `procapi`, `procend`, `nproc`, `chain` | Fork, Exit, Wait, Chain | `q9x86_proc`, `q9x86_task`, `q9x86_load` |
| `debug`, `trace`, `ringbuf` | Diagnoseausgabe | `q9x86_debug`, `q9x86_fmt` |
