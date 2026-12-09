# Q9-Kernel für x86

Englische Fassung: [README.md](README.md)

Kernel des Q9-Systems für 32-Bit-x86 (80386 Protected Mode). Er bootet in
QEMU, findet Module im Boot-Speicher, startet daraus Prozesse im
Benutzer- und im Systemzustand und bedient Systemaufrufe über `INT 0xFF`.
Bestehende x86-Programme und Systemmodule für die Q9-Schnittstelle laufen
unverändert: I/O-Manager, Datei- und Netzmanager, Treiber, Shell und
Grafikoberfläche.

## Stand

| Bereich | Status |
|---|---|
| Boot | Multiboot-1-Einstieg (`qemu -kernel`), eingebettetes und verlinktes `kernel`-Systemmodul, flache GDT mit TSS, IDT mit 256 Vektoren |
| Plattform | Erforderliches `platform`-Systemmodul stellt 8259-PIC- und 8254-PIT-Funktionen bereit |
| Interrupts | 8259-PIC auf `0x40`–`0x4F`, 8254-PIT als Takt, Routinenlisten für `Q$Irq` |
| Konsole | COM1 im Kern; mit Systemmodulen auch Tastatur/VGA |
| Speicher | Arena mit 16-Byte-Raster, adresssortierte Freiliste |
| Module | Header-Prüfung (Sync, Parität, CRC), Relokation, Moduldirectory mit Unterverzeichnissen |
| Prozesse | Prozesstabelle aus dem Init-Modul, Scheduler mit Altern, Mindestpriorität, Zeitscheiben, Threads |
| Zustände | Module mit Supervisor-Attribut laufen in Ring 0, alle anderen in Ring 3 mit eigenem Kernel-Stack (16 KiB) |
| Dienste | alle Dienste der Q9-Diensttabelle (75 im Benutzerzustand) außer 82, 91, 92; siehe `q9k_svcnum.h` |
| Debugger | `Q$Dfork`, `Q$Dforkm`, `Q$Dexec`, `Q$Dexit`, `Q$Dattach` mit Einzelschritt und Haltepunkten |
| Fehler | Ausnahmen gehen an die Routinen des Prozesses (`Q$Strap`) oder beenden ihn; ein Fehler im Kern führt zur Panic mit Registerabbild |

## Namen

Die Nummern der Dienste und Fehler sind durch die Q9-Schnittstelle
festgelegt, damit bestehende Programme laufen. Die Namen sind die des
Q9-Systems:

| Art | im Text | im Code | Beispiel |
|---|---|---|---|
| Kerndienst | `Q$Name` | `Q9_SVC_NAME` | `Q$Link` = `Q9_SVC_LINK` = 32 |
| I/O-Dienst | `Q$Name` | `Q9_IO_NAME` | `Q$Open` = `Q9_IO_OPEN` = 159 |
| Fehler | `QErr$Name` | `Q9_ERR_NAME` | `QErr$MNF` = `Q9_ERR_MNF` = `0xDD` |
| Signal | `QSig$Name` | `Q9X_SIG_NAME` | `QSig$Wake` = 1 |

## Aufbau

Die x86-Portquellen und Tests liegen in diesem Ordner. Der gemeinsame 32-Bit-C-Kern liegt in `../kernel_common/`.

- **Gemeinsamer 32-Bit-Kernel:** `kernel_common/q9k_*` enthält Kaltstart,
  Loader-Übergabe, Prozess- und Task-Lebenszyklus, Trap- und Servicedispatch,
  Debugger, Modullader und Kernelmanager für x86 und ESP32. Beide Builds kompilieren direkt dieselben gemeinsamen Quelldateien.
- **x86-spezifisch:** `q9x86_entry.S` (Boot und Kernel-Modulkopf), `platform.S` (PIC/PIT-Plattformmodul), `q9x86_isr.S` (Interrupt-Stubs),
  `port/q9_port_frame.h` (Registerabbild), `q9x86_gdt`, `q9x86_trap_init`
  (IDT), `q9x86_platform` (Modulbindung), `boot/multiboot.c`, `q9x86_console` und
  `q9x86_native.S` (Q9-Aufrufe in der Registerkonvention der Systemmodule).
- **Kerndienste:** Die gemeinsamen Implementierungen umfassen `q9k_svc`,
  `q9k_task`, Events, Semaphoren, Sperren, Alarme, Auskunftsdienste,
  Moduldirectory, Dateilader, Debugger, Systemmodulstart und Kaltstart.
- **Testmodule:** `tests/modules/*.S`, handgeschriebene positionsunabhängige
  Module; `q9x86_modfix` trägt Größe und Header-Parität ein.
- **Host-Werkzeug:** `q9x86_modcheck <Moduldatei>...` prüft Header und
  Relokation beliebiger Moduldateien.

## Bauen und Testen

Voraussetzungen: `clang` (Ziel `i386-unknown-none-elf`), `ld.lld`,
`qemu-system-i386`.

```sh
cd kernel/kernel_x86
sh tests/build_host_tests.sh   # Host-Testsuiten (Quellen in tests/)
sh run_qemu_test.sh            # baut Kernel und Bootfile, bootet in QEMU, prüft das Log
```

`build.sh` kennt die Varianten `Q9X_VARIANT=test` (Standard, mit Selbsttest
und automatischem QEMU-Ende) und `Q9X_VARIANT=release`. Von Hand:

```sh
qemu-system-i386 -kernel build/q9kernel.elf -initrd build/bootfile -serial stdio -display none
```

Der QEMU-Test deckt ab: Vektor-Stubs, Arena, Takt, Prozesswechsel,
Ring 3 und Ring 0, Schutzverletzung, Ausnahmen, Warten auf Kinder,
Signale mit Intercept-Routine, Systemmodule mit eigenen Diensten,
Systemglobals, Blockieren im Systemzustand, Events und Usemaphoren, Zeit,
Namen, Bibliotheken, Auskunftsdienste, Alarme, `Q$Chain`, CRC,
Ausnahme-Routinen, Datenmodule, Semaphoren, Prioritäten, Trap-Handler,
Moduldirectory-Unterverzeichnisse, Threads, Prozesssteuerung
(`Q$Sspd`, `Q$Aproc`, Signal-Warteschlange), Restzeit von `Q$Sleep`,
die Debugger-Schnittstelle (Testmodul `q9dbgt`) und eine
Speicherleck-Prüfung. Der Host-Test des Schedulers prüft die
Mindestpriorität.

### Mit bestehenden x86-Modulen

`run_qemu_orig.sh` hängt bestehende x86-Module (nicht im Repo) an das
Bootfile und baut mit `Q9X_TRACE`, das jeden fehlschlagenden Dienstaufruf
meldet. Die Module liegen in `Q9X_ORIG_DIR`; ein Name mit `/` wird direkt
von diesem Pfad genommen.

```sh
Q9X_ORIG_DIR=/pfad/zu/den/modulen Q9X_PARAMS='shell' \
    sh run_qemu_orig.sh q9io ioman scf <treiber> <deskriptor> shell <bibliothek>
```

Umgebungsvariablen:

| Variable | Bedeutung |
|---|---|
| `Q9X_PARAMS` | Parameterzeile des ersten Prozesses |
| `Q9X_INPUT`, `Q9X_INPUT_DELAY`, `Q9X_INPUT_FILE`, `Q9X_INPUT_PACE` | Eingabe über COM1 (`\r` = Zeilenende, `\033` = Dateiende) |
| `Q9X_KEYS` | Eingabe über die PC-Tastatur (QEMU-Monitor) |
| `Q9X_BOOT=orig` | Bootfile nur aus den angegebenen Modulen, ein eigenes Init-Modul ist darunter |
| `Q9X_CONSOLE`, `Q9X_INIT_PARAMS` | Konsole und Startzeile dieses Init-Moduls ändern (nur in der Arbeitskopie) |
| `Q9X_DISK` | Plattenabbild als erste IDE-Platte (Snapshot, wird nie verändert) |
| `Q9X_NIC`, `Q9X_HOSTFWD`, `Q9X_GUEST_ADDR` | Netzwerkkarte, Portweiterleitung vom Host |
| `Q9X_QEMU_MEM`, `Q9X_QEMU_TIMEOUT` | Speicher (MiB), Watchdog (s) |
| `Q9X_MONITOR_SCRIPT` | zeitgesteuerte QEMU-Monitor-Befehle (`wait N`, `mouse_move`, `screendump`) |
| `Q9X_QEMU_DEBUG` | QEMU-Protokoll nach `$Q9X_WORK/qemu.log` |
| `Q9X_TRACE_PROC` | jeden Dienstaufruf eines Prozesses protokollieren |
| `Q9X_WORK` | Arbeitsverzeichnis (Standard `/tmp/q9x86-orig`) |

Beendet der Watchdog QEMU, stehen Register und Stack in
`registers.txt` und der Bildschirm in `screen.ppm` im Arbeitsverzeichnis.

Lokal geprüft mit bestehenden x86-Modulen: Boot von einem Plattenabbild
mit Shell und Startdatei, Dateisystem auf Platte und RAM-Disk,
Ausgabeumleitung und Pipes, Netzwerk (`ping`, Telnet- und FTP-Zugang von
außen), Grafikoberfläche mit Start-Menü, Terminalfenster und
Dateimanager, sowie die Dienstprogramme zum Anhalten von Prozessen
(`Q$Sspd`) und zum Aufruf des Systemdebuggers (`Q$Sysdbg`).

## Festlegungen der Q9-Schnittstelle (x86)

- **Systemaufruf:** `EAX` (und meist auch `ECX`) zeigt auf einen
  Parameterblock, dann `INT 0xFF`. Blockkopf: Funktionscode (16 Bit),
  Edition (16 Bit), Fehlercode bei +4, Blockgröße bei +8, Parameter ab +12.
  Die Blöcke sind auf 2 Byte gepackt.
- **Verteiler:** getrennte Tabellen für Aufrufer im Benutzer- und im
  Systemzustand, 16 Byte je Eintrag (Routine, Daten, reserviert, Edition
  von/bis). Unbekannter Code: `QErr$UnkSvc` (`0xD0`), Edition außerhalb
  des Bereichs: `QErr$Param` (`0xE1`). Systemmodule melden mit `Q$Ssvc`
  eigene Dienste an und werden in ihrer Registerkonvention gerufen
  (`EAX` = Block, `EBX` = Daten, Deskriptor und Registerabbild auf dem
  Stack).
- **Prozessstart:** Speicher aus Datenbereich, Stack, Parameterkopie und
  32-Byte-Startblock am oberen Ende. `EAX` zeigt auf den Startblock, `EBX`
  auf die Daten (mit Bias), `ESP` auf die Parameter, alle anderen Register
  0. Ein Prozess endet mit `Q$Exit`.
- **Selektoren:** Systemzustand `0x20`/`0x38`, Benutzerzustand
  `0x2B`/`0x33`; im Systemzustand liefert `FS:[0]` die Systemglobals
  (`0x1B60` Byte, Dienst-Einsprung bei `+0xA8C`).
- **Registerabbild:** `0x40` Byte (Segmentregister, `EDI`…`EAX` mit `CR0`
  an der Stelle von `ESP`, Vektor, `EIP`, `CS`, Flags, `ESP`, `SS`);
  Offsets in `q9k_frame.h`.
- **Init-Modul:** Systemmodul `init`, sein Ausführungsoffset zeigt auf den
  Konfigurationssatz (Prozesszahl, Event-Tabelle, Takt, Zeitscheibe,
  Prioritäten, Mindestpriorität, Max-Alter, Signal-Warteschlange,
  Startmodule, erster Prozess).
- **Systemmodule:** beim Kaltstart aus den Listen des Init-Moduls
  gestartet (Pre-I/O, Erweiterungen, I/O-Manager): `EAX` = Systemglobals,
  `EBX` = Datenbereich. Bei jedem Fork ruft der Kern `Q$Iofork`, bei jedem
  Ende `Q$Ioexit` des I/O-Managers.
- **Prozesse im Q9-Layout:** Jeder Prozess hat einen Deskriptor und einen
  Prozessdatensatz (`q9k_osproc.h`); Systemmodule sehen nur diese, über
  die Prozesstabelle (Globals `+0x7C`), den aktuellen Prozess (`+0x80`),
  `Q$Findpd` und als Argument ihrer Dienstroutinen.
- **Warten und Wecken:** Das Wecksignal und `Q$Aproc` holen einen Prozess
  aus jedem Wartezustand (Schlaf, `Q$Wait`, Event, Semaphor, angehalten);
  läuft er gerade, bleibt ein Merker, der den nächsten Schlaf oder das
  nächste Event-Warten sofort beendet. `Q$Sleep` meldet Restzeit und
  Signal. Ein Prozess im Systemzustand wird nicht verdrängt; blockiert
  ein Dienst, verlässt er die CPU, sein Zustand bleibt auf seinem
  Kernel-Stack. Das gilt auch für einen Prozess im Systemzustand, der
  Dienste über den Diensteinsprung der Globals aufruft, ohne `INT 0xFF`
  (gezählt in `Q9X_Process.sys_calls`): Eine anstehende Umschaltung wartet,
  bis er seinen äußersten Dienst verlässt, ein Kill oder Signal, bis er
  wieder in seinem eigenen Code ist (Testmodul `q9nopre`).
- **Signale:** Warteschlange je Prozess (Größe aus dem Init-Modul,
  `Q$Sigrs`), Sperre mit `Q$Sigmask`, Löschen mit `Q$Clrsigs`; ein Platz
  bleibt den Signalen unter 32 vorbehalten.
- **Scheduler:** Altern mit Höchstalter, Prozesse unter der
  Mindestpriorität laufen nicht (außer im Systemzustand), beides über
  `Q$Setsys` änderbar.
- **Moduldirectory:** Knoten im Q9-Layout (Globals `+0x74`, Adressbaum
  `+0x78`), Unterverzeichnisse, aktuelles und alternatives Verzeichnis je
  Prozess.
- **Events, Sperren, Alarme, Semaphoren:** Datensätze im Q9-Layout
  (Events: Tabelle bei Globals `+0x70`, Größe aus dem Init-Modul).
- **Debugger-Schnittstelle:** Ein mit `Q$Dfork` gestartetes Kind wartet
  im Zustand `d` auf seinen Debugger; seine Register stehen im
  Registerpuffer des Debuggers (Layout des Registerabbilds). `Q$Dexec`
  lässt es laufen: Modus 1 mit INT3 an bis zu 16 Adressen (nur solange
  das Kind läuft), Modus 2/3 mit Einzelschritt, Haltepunktliste und
  Zähler. Es hält bei Haltepunkt, Zählerende, Ausnahme, Signal,
  `Q$Chain`, `Q$Exit` und `Q$Fork`. `Q$Dexit` beendet es, `Q$Dattach`
  übernimmt einen laufenden Prozess.

## Vorläufig oder offen

Die Stellen im Code sind mit `[PROVISIONAL]` markiert.

- **Kein Speicherschutz in Hardware:** Ring 3 verhindert privilegierte
  Befehle, aber ohne Paging kann jeder Prozess jeden Speicher lesen und
  schreiben. `Q$Chkmem` prüft dagegen Bereiche: Ein Prozess im
  Benutzerzustand darf seinen eigenen Speicher nutzen (Daten und Stack,
  `Q$Srqmem`-Blöcke, Bibliotheksdaten, Stacks seiner Threads), jedes Modul
  lesen und Datenmodule schreiben; der Systemzustand darf alles. I/O-Manager
  und Dateimanager prüfen damit die Puffer, die ihnen ein Programm übergibt
  (Testmodul `q9iomp`).
- **Dienste mit gesperrten Interrupts:** Interrupt-Routinen laufen auf dem
  Kernel-Stack des unterbrochenen Prozesses; Alarme werden direkt im Takt
  abgearbeitet. `Q$Sleep(1)` aus dem Systemzustand schläft deshalb einen
  Tick statt nur die Zeitscheibe abzugeben.
- **Threads:** Der Exit-Status eines nicht gelösten Threads wird nicht
  aufgehoben; die Thread-Tabelle der Prozessdaten wird nicht geführt. `Q$Chain`
  scheitert mit `QErr$TState`, solange andere Threads leben.
- **Debugger:** Segmentregister werden nicht aus dem Puffer übernommen,
  Threads lassen sich nicht übernehmen; bereits debuggte Prozesse werden
  abgelehnt; wird der wartende Debugger durch
  ein Signal geweckt, hält auch das Kind an.
- **Ausnahmen im Systemzustand:** Der Ausnahme-Einsprung eines Moduls
  (`Q$Strap` für Aufrufer im Systemzustand) wird nicht bedient.
- **Teilweise gefüllt:** Systemglobals und Deskriptor enthalten nur die
  Felder aus `q9k_osglob.h` und `q9k_osproc.h`; das Feld für den
  statischen Speicher der Prozessdaten dient Trap-Handlern ohne eigenen
  Speicher als Basis.
- **Einzelheiten:** `Q$Cmpnam` meldet bei Platzhaltern als Differenz nur
  1; `Q$Load` gibt den ungenutzten Rest des Blocks nicht zurück;
  `Q$Srqmem` ignoriert den Speichertyp; `Q$Retpd` nimmt nur Deskriptoren aus
  `Q$Allprc` an; `Q$Nproc` stellt einen noch laufenden Aufrufer zurück in
  die aktive Warteschlange; höchstens 32 Moduldirectories,
  deren Rechte beim Suchen nicht geprüft werden.
- **Bootpfad:** Multiboot lädt weiterhin `q9kernel.elf`; das laufende Kernelabbild enthält zusätzlich ein gültiges, verlinktes Q9-`kernel`-Systemmodul. Ein eigener x86-Q9Bootloader fehlt noch.

## Nächste Schritte

1. Gemeinsamen Code mit dem 68k-Kernel nach `kernel/kernel_common`
   ziehen.
2. Threads und die Debugger-Schnittstelle mit echten Nutzern erproben.
3. Paging und Speicherschutz.
4. Boot von Platte: Kernel als Q9-Modul mit eigener Boot-Vorkette.
5. Interrupts während der Dienste freigeben, Alarme im Systemprozess.
