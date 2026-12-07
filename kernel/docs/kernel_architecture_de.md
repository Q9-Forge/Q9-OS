# Q9-Kernelarchitektur und interne ABI

Englische Fassung: [kernel_architecture.md](kernel_architecture.md)

Stand: Version 0.2 (2026-12-06). **MUSS**, **DARF NICHT**, **SOLLTE** und **KANN** sind
verbindlich; **offen** kennzeichnet, was noch zu entscheiden ist. Die zustandslose Basis- und
Kernel-Policy-Schicht in `kernel/kernel_common/` (23 Komponenten, 20 Hosttest-Suiten / 120
C89/C11-Konfigurationen) ist umgesetzt und in `kernel_68k`, `kernel_x86` und `kernel_arm64`
angebunden.

## 1. Zweck

Dieses Dokument legt die interne Grenze fest zwischen einem gemeinsamen C-Kern
(`kernel_common/`), den äußeren Schnittstellen des Q9-Systems (ABI-Adapter) und den CPU- und
Plattform-Ports. Die äußere ABI selbst beschreibt es nicht: Dienstnummern, Register,
Aufrufblöcke, Fehlernummern und Modulformate bleiben in den ABI-Adaptern.

Ziele: ein weitgehend portabler C-Kern; Kompatibilität von Diensten und Modulen über Adapter;
kleine Ziele ohne MMU ebenso wie größere geschützte; klare Grenzen für Assembler, Hardware und
Diagnose.

## 2. Referenz je Ziel

| Ziel | Referenz | Stand |
|---|---|---|
| 68k | Verhalten des 68k-Kernels (`kernel_68k/`) und die Q9-Schnittstellendokumente | Hauptreferenz |
| x86 | Schnittstelle von `kernel_x86/` (Aufrufblöcke, Editionen) | zweite Referenz |
| ARM64 | `kernel_arm64/` (64-Bit LP64, `virt` und Pi 400 mit byte-identischem relokatierbarem `kernel.mod` und `boot_environment.h`-Vertrag) | dritte Referenz |
| 6809 | Level und Dienstumfang noch zu wählen | offen |

Jede Aussage zur Kompatibilität wird als **geprüft**, **dokumentiert**, **wahrscheinlich** oder
**offen** gekennzeichnet.

## 3. Unabhängige Konfigurationsachsen

CPU, Plattform, äußere ABI, Kernelprofil (Development/Atomic), Allokator (Standard/Buddy),
MMU-Backend (flach/Hardware) und MMU-Politik (`default`/`off`/`auto`/`required`) sind
unabhängig. Atomic bedeutet nicht Buddy; Development bedeutet nicht Hardware-MMU.
Bauoptionen: `Q9M_KERNEL_VARIANT=development|atomic` und eine eigene Allokator-Option.

## 4. Schichten

- **Common** besitzt Lebenszyklen der Objekte, Scheduling-Politik, Wartezustände,
  Moduldirectory, Speicherobjekte, interne Fehler, Zeitumrechnung, Warteschlangen, Referenzen
  und optionale Diagnose-Ereignisse. Es DARF NICHT auf Zielregister, feste Adressen der
  Systemglobalen, Seitentabellenformate, Interrupt-Controller oder äußere Dienstnummern
  zugreifen.
- **ABI-Adapter**: prüft und übersetzt äußere Aufrufe, Benutzerdaten, Ergebnisse und Fehler.
  Parser und Lader der Modulformate gehören hierher.
- **CPU-Port**: Interruptzustand, Kontextwechsel, atomare Operationen, Barrieren,
  Fehlereinsprung, Benutzerkopien, Aktivieren von Adressräumen, Cache- und TLB-Operationen.
- **Plattform-Port**: RAM-Karte, Timer, Interrupt-Controller, frühe Konsole, Bootparameter,
  DMA-Grenzen, Quittierung der Geräte.

## 5. Typen, Fehler und Build-Modell

`kernel/kernel_common/q9k_base.h` unterstützt sowohl 32-Bit- (`68k`, `x86`) als auch
64-Bit-LP64-Ziele (`ARM64`), ohne von der Breite von `long` oder Host-Zeigern abzuhängen. Typen
fester Breite (`uint8_t`, `int16_t`, `uint16_t`, `int32_t`, `uint32_t`, `size_t`, `uintptr_t`)
stammen aus `<stdint.h>` oder dem `Q9K_NO_STDINT`-Fallback (für Toolchains ohne `<stdint.h>` wie
den 68k-Cross-Compiler), abgesichert durch Compile-Zeit-Prüfungen einschließlich
`sizeof(uintptr_t) == sizeof(void *)`. `long`, `unsigned long` und `UL`-Literale DÜRFEN in
`kernel_common/` NICHT verwendet werden. Gespeicherte Formate werden mit expliziten,
endian-sicheren Lese- und Schreibfunktionen (`q9k_endian`) behandelt; Common-Zeiger werden nie als
physische, Modul- oder Benutzeradressen gespeichert.

`kernel_common/` nutzt ein **Dual-Linkage-Modell** aus derselben C89/C11-Quellbasis:

- **Externe Linkage (Standard):** Jede `q9k_*.c`-Datei wird einmal kompiliert und als Objektdatei
  gelinkt (genutzt von `kernel_68k/build.sh` mit `-dQ9K_NO_STDINT`, `kernel_x86/build.sh` und
  `kernel_arm64/build.sh` mit `-DQ9K_EXTERNAL_LINKAGE`).
- **Header-only (`Q9K_HEADER_ONLY`):** Wird `Q9K_HEADER_ONLY` vor dem ersten `q9k_*.h`-Include
  definiert, werden `Q9K_API`/`Q9K_PRIVATE` zu `static inline` und der Header zieht die zugehörige
  `.c`-Implementierung ein (genutzt von Single-File-Hosttests und eigenständigen Test-Builds).
  `q9k_base.h` erzwingt einen Mode-Mix-Schutz, damit beide Modi innerhalb einer Übersetzungseinheit
  nicht versehentlich gemischt werden können.

Common liefert `Q9K_ERR_OK` (`0`) oder gemeinsame `Q9K_ERR_*`-Werte (`q9k_errno.h`). Jeder
ABI-Adapter bildet sie ausdrücklich ab, wo sein äußerer Fehlerraum abweicht (siehe Abschnitt 22).
Der gemeinsame Fehlersatz umfasst ungültiges Argument oder ungültige Adresse, Speicher- oder
Ressourcenmangel, nicht gefunden, existiert, belegt, keine Berechtigung, nicht unterstützt,
Zeitüberschreitung, unterbrochen, beschädigt, würde blockieren und unbekannter Dienst.

## 6. Objekte und Besitz

Ein Prozess besitzt Berechtigungen, Adressraum, Modulreferenzen, Prozessstatus und gemeinsame
Pfade. Ein Thread gehört zu genau einem Prozess und besitzt CPU-Kontext, Stacks,
Scheduling-Zustand und den Grund, aus dem er wartet. Weitere Objekte: Adressräume,
Modulreferenzen, Pfade, Warteobjekte, Timer und Alarme, Synchronisationsobjekte,
IRQ-Registrierungen.

Prozessressourcen werden genau einmal freigegeben, beim Prozessende; ein Thread-Ende gibt nur
frei, was dem Thread gehört. Prozesszustände: `CREATING`, `RUNNING`, `EXITING`, `ZOMBIE`,
`DEAD`. Thread-Zustände: `NEW`, `READY`, `RUNNING`, `BLOCKED`, `SLEEPING`, `STOPPED`,
`EXITING`, `ZOMBIE`, `IDLE`.

Der Scheduler plant Threads ein. Ein 68k-Prozess wird zu einem Prozess mit einem Hauptthread.
Wem Signale, Wartezustände, Ende und Pfade in Prozessen mit mehreren Threads gehören, ist
**offen**.

## 7. Kontext und Sperren

Version eins ist ein präemptiver Einprozessor-Kernel. Jede interne Funktion nennt die Kontexte,
in denen sie laufen darf: `BOOT`, `THREAD`, `SYSCALL`, `IRQ`, `FAULT` oder `PANIC`. IRQ-Code
schläft nicht und nutzt keine gewöhnliche Speicheranforderung. Interrupt-Sperren stellen den
vorigen Zustand wieder her und dürfen verschachtelt werden. Kritische Abschnitte blockieren
nicht und wechseln keinen Kontext.

Solange keine vollständige Sperrreihenfolge existiert: keine Speicheranforderung unter
Scheduler- oder IRQ-Schutz; kein Warten mit gehaltener Objektsperre; nur eine Objektsperre
ohne dokumentierten Rang; Aufwecken nur über die Scheduler-Schnittstelle.

## 8. Scheduler

Common besitzt Bereit- und Wartelisten, Prioritäten, Alterung, Zeitscheiben, Abgeben,
Blockieren und Aufwecken. Der Port liefert Ticks, Interrupt-Schutz und den physischen
Kontextwechsel.

Blockieren betrifft nur den aufrufenden Thread. Ein Idle-Thread existiert immer. IRQ-Code darf
einen Thread bereit machen, schläft aber nicht. Zustand und Listenzugehörigkeit ändern sich
atomar. Ein Prozessende beendet seine Threads, bevor Prozessressourcen freigegeben werden.
Äußere Prioritäten werden übersetzt. Prioritätsbereiche, Alterung, Prioritätsvererbung,
Zeitscheiben und harte Echtzeitgrenzen sind **offen**; das geprüfte 68k-Verhalten ist die
erste Referenz.

## 9. Dienstgrenze

Common hat einen eigenen Namensraum für Dienste. Der CPU-Einsprung sichert einen
vollständigen Rahmen; der ABI-Adapter wählt den Dienst, prüft Berechtigung, Größen, Überlauf
und Benutzerbereiche, erzeugt typisierte Argumente, ruft Common auf, bildet Ergebnisse und
Fehler ab und lässt den Port den Kontext wiederherstellen.

Ein Zeiger auf einen Trap-Rahmen wird nie in einem langlebigen Objekt gespeichert. Blockierte
Aufrufe setzen in einem vom Port definierten gesicherten Thread-Kontext fort. Q9-Erweiterungen
bieten Versions- und Fähigkeitsabfragen und werden je ABI auf Kollisionen geprüft. Den
Debug-Steuerdienst des 68k-Kernels (`Q9DBG_CALLCODE`, `0x7F`) gibt es nur im
68k-Development-Kernel; eine x86-Nummer wird nach einer Kollisionsprüfung gewählt.

## 10. Allokator

Common bietet eine austauschbare Schnittstelle zum Anfordern, Freigeben und Abfragen. Der
Standard-Allokator (16-Byte-Raster) bleibt Vorgabe. Ein Buddy-Allokator ist unabhängig vom
Profil, optional und nicht umgesetzt; er kommt nur, wenn Messungen von Latenz, Fragmentierung
und Spitzenspeicher es verlangen. Für die Arena noch festzulegen: Verschmelzen und
Fragmentierung, Verhalten bei null, Überlauf und Ausrichtung, Regeln beim Booten und zur
Laufzeit, Statistik, IRQ-Vertrag. Gewöhnliche Speicheranforderung ist im IRQ-Kontext verboten.

## 11. MMU und Adressräume

Die MMU ist optional. Common besitzt die Bedeutung von Adressräumen und Rechten; der Port setzt
Tabellen oder Segmente um und meldet seine Fähigkeiten (getrennte Räume, R/W/X,
Benutzer/Kernel, Granularität, Invalidierung, Fehler, Cache-Abgleich). Port-Operationen:
anlegen, zerstören, aktivieren, einblenden, ausblenden, schützen, dazu Benutzerkopien.

Flache Ziele dürfen ein gemeinsames Adressraumobjekt nutzen; Benutzerkopien prüfen trotzdem
Nullzeiger, Überlauf und RAM-Grenzen. Politiken: `default`, `off`, `auto`, `required`.
`required` MUSS den Boot abbrechen, wenn eine geforderte Fähigkeit fehlt, und darf nie still in
den flachen Modus zurückfallen. Für jeden Schutzdienst ist das Verhalten ohne MMU noch
festzulegen.

## 12. Q9-Erweiterung des Init-Moduls

Der 68k-Kernel erkennt eine optionale 64-Byte-Erweiterung des Init-Moduls, gefunden über die
Felder für Offset und Größe der Erweiterung im Modulkopf. Init-Module ohne sie bleiben gültig.

| Offset | Größe | Feld | Stand |
|---|---:|---|---|
| `+0x00` | 4 | Signatur `Q9IE` | umgesetzt |
| `+0x04` | 2 | Version 1 | umgesetzt |
| `+0x06` | 2 | Flags, reserviert | reserviert |
| `+0x08` | 4 | Anzahl CPUs; 0 bedeutet eine | umgesetzt |
| `+0x0C` | 1 | MMU-Politik: 0 default, 1 off, 2 auto, 3 required | vorgeschlagen |
| `+0x0D` | 3 | reserviert, null | vorgeschlagen |
| `+0x10` | 4 | geforderte MMU-Fähigkeitsbits | vorgeschlagen |
| `+0x14` | 44 | reserviert, null | Reserve für Version 1 |

Felder, die breiter als ein Byte sind, sind auf 68k big-endian und werden auf Grenzen geprüft.
Ein inkompatibles Layout bekommt eine neue Version. Unbekannte optionale Felder werden
ignoriert; unbekannte geforderte Fähigkeiten brechen den Boot sauber ab.

## 13. Module und Lader

6809, 68k, x86 und ARM64 behalten zielspezifische Lader und ABI-Adapter, teilen sich aber
neutrale Validierungs- und Verzeichnislogik, wo die Formate übereinstimmen (`q9k_modcheck` über
68k/x86/ARM64; `q9k_module`, `q9k_initmod` und `q9k_moddir` über Little-Endian-x86 und ARM64).
Jeder Parser prüft Sync-Bytes, Mindestkopf, Grenzen, Offsetrechnung, Parität und CRC, Namen,
Relokations- und Initialisierungslisten und Zielanforderungen. Common verwaltet Referenzen und
Lebensdauer und liest einen fremden Kopf nie über einen nativen Cast.

## 14. I/O-Grenze

Der erste Schritt behält die bestehende Schnittstelle des I/O-Managers auf 68k bei. Common darf
Lebensdauer, Referenzen und Wartezustände von Pfaden verwalten, setzt aber weder
68k-I/O-Register noch x86-Aufrufblöcke voraus. Q9-Dateimanager liegen hinter einer internen
I/O-Schnittstelle; nicht reentrante Dateimanager werden serialisiert. Die endgültige Grenze
zwischen Common, I/O-Manager und Dateimanagern ist **offen**.

## 15. Vertrag des CPU-Ports

Interrupts sichern und wiederherstellen, Leerlauf und Halt, Kontext anlegen und wechseln,
monotone Zeit, Benutzerkopien, Speicherbarrieren, Befehlssynchronisation und optionale
MMU-Operationen. Kontextstrukturen sind außerhalb des Ports undurchsichtig; nur der Port kennt
Registerreihenfolge, Ausnahmerahmen, Stack-Ausrichtung und Rücksprungbefehle.

## 16. Interrupts, Fehler und Zeit

IRQ-Handler melden „nicht behandelt“, „behandelt“ oder „neu einplanen“. Vektoren und
Quittierung sind Plattformsache. Ticks sind monoton; Kalenderzeit ist getrennt;
Zeitüberschreitungen rechnen mit Überlauf. Fehler werden auf Ursache, Zugriff, Adresse und
Thread vereinheitlicht; der ABI-Adapter bildet sie auf Signale, Prozessfehler oder den
Debugger ab. Ein nicht behebbarer Kernelfehler führt in den Panic-Pfad.

## 17. Development, Atomic und Protokoll

Development behält Dienst- und interne Ablaufverfolgung, Filter, Ringpuffer und den privaten
Steuerdienst. Der 12-Byte-Trace-Kopf (big-endian) des 68k-Kernels bleibt kompatibel. Atomic
enthält keine Trace-Haken auf heißen Pfaden, keinen ungenutzten Trace-Speicher und keinen
Development-Verteiler; der Steuerdienst liefert dort `QErr$UnkSvc`. Protokollieren ändert nie
Ergebnisse, fordert keinen gewöhnlichen Speicher an und blockiert nie auf fatalen Pfaden.

| Bereich | Development | Atomic |
|---|---|---|
| Kerneldienste | vollständig | gleiches Verhalten bei regulären Diensten |
| Protokoll, Trace | Steuerdienst, Filter, Ringpuffer, Haken | fehlt |
| Debug und Schutz | soweit ABI und Hardware es erlauben | nur, was das Ziel zusagt |
| Zweck | Diagnose und Entwicklung | kleiner, schneller Laufzeitkernel |

## 18. Boot und Fehlerfälle

Bootphasen: CPU-Einsprung, Plattform und RAM erkennen, Module und Init prüfen, Fähigkeiten und
MMU-Politik wählen, Allokator, Objekte und Backend, Idle-, System- und erster Benutzerthread,
dann Timer, Interrupts und Scheduler. Jede Phase hat einen eindeutigen Status und einen frühen
Diagnoseweg ohne Speicheranforderung.

Benutzerfehler liefern einen Fehler; behebbare Prozessfehler signalisieren oder beenden den
Prozess; Ressourcenmangel hinterlässt keine halben Objekte; beschädigter Kernelzustand führt in
den Panic-Pfad; eine fehlende `required`-Fähigkeit bricht den Boot sauber ab.

## 19. Ressourcengrenzen

Grenzen für Prozesse, Threads, Pfade, Module, Ereignisse, Alarme und IRQs sind ausdrücklich
festgelegt. Kleine Ziele dürfen feste Tabellen nutzen; wachsende Konfigurationen haben trotzdem
Höchstwerte und ein definiertes Fehlverhalten. Kein Wachstum im IRQ-Kontext; Init-Werte werden
auf Bereich und Überlauf geprüft.

## 20. Konformität und Reihenfolge

Ein konformer Port hält Zielregister und Dienstnummern aus Common heraus, liest Formate endian-
und grenzensicher, bildet jeden äußeren Aufruf auf Adapter, Dienst und Fehler ab, hält die
geforderten Kontexte ein, ändert Wartezustände atomar, beachtet MMU-Politiken, hat
Development-Diagnose und keine in Atomic, hinterlässt bei Beschädigung oder Mangel keine halben
Objekte und hält den 68k-, x86- und ARM64-Kernel bau- und bootfähig.

Reihenfolge und Stand:

1. Common-Typen, Statuswerte, Dual-Linkage-Basis (`q9k_base`, `q9k_errno`) — **umgesetzt**.
2. Endian-, Modulprüf-, String-, Arena- und Formatierer-Primitive (`q9k_endian`, `q9k_modcheck`,
   `q9k_string`, `q9k_arena`, `q9k_ringbuf`, `q9k_date`, `q9k_bitmap`, `q9k_fmt`) — **umgesetzt**.
3. Gemeinsame Little-Endian-Modulvalidierung, Init-Parser und Modulverzeichnis (`q9k_module`,
   `q9k_initmod`, `q9k_moddir`) — **umgesetzt** (`kernel_arm64/build.sh` kompiliert null
   `kernel_x86/*.c`).
4. Kernel-Policy- und Diagnose-Bausteine (`q9k_time`, `q9k_sched`, `q9k_event`, `q9k_sig`,
   `q9k_sema`, `q9k_alarm`, `q9k_trace`, `q9k_irqtab`, `q9k_lock`, `q9k_proc`) — **umgesetzt**.
5. Endgültige P0-Entscheidungen zu Prozess-/Thread-Modell, Sperrreihenfolge und I/O-Grenze — **offen**.
6. Gemeinsamer Prozess-/Thread-Lebenszyklus, Wartezustände und `ioman_common` — **offen**.
7. MMU-Politik des Init-Moduls — **offen**.
8. Weitere CPUs (6809), Buddy-Allokator, vielleicht SMP — **offen**.

## 21. Offene Entscheidungen

| Prio | Entscheidung | Ausgangspunkt |
|---|---|---|
| P0 | Prozess- und Thread-Modell | Abschnitt 6; Besitz von Signalen, Warten und Ende je Dienst |
| P0 | Nebenläufigkeit und Sperren | zunächst Einprozessor; Kontext, Sperrreihenfolge und Blockieren je Funktion |
| P0 | Interne Dienst-, Typ- und Fehler-ABI | Typen fester Breite, interne Fehler, Abbildung nur im Adapter |
| P0 | Namensraum für Dienste und Erweiterungen | Nummern je ABI; versionierte Q9-Erweiterungen mit Kollisionsprüfung |
| P0 | I/O-Grenze | Common, I/O-Manager, Dateimanager; zuerst die bestehende 68k-Schnittstelle |
| P0 | Schutzdienste ohne MMU | je Dienst: eingeschränkter Erfolg, definierter Fehler oder kein Dienst |
| P1 | Scheduler und Echtzeitvertrag | Prioritäten, Zeitscheiben, Präemption, Vererbung; harte Grenzen erst nach Messung |
| P1 | Ressourcengrenzen | feste, wachsende oder konfigurierbare Tabellen; feste Grenzen auf kleinen Zielen |
| P1 | Modulauswahl und Vertrauen | Editionswahl, Zugriff, CRC/Parität, Relokationsgrenzen, defekte Module |
| P1 | Fehler, Panic, Diagnose | welche Fehler einen Prozess beenden oder den Kernel anhalten; kleiner fataler Pfad in Atomic |
| P1 | Portabilität | C-Teilmenge, Compileranforderungen, Endianness, Ausrichtung, wo Assembler erlaubt ist |
| P1 | SMP | nicht in Version 1; Verträge so, dass ein späterer SMP-Port möglich bleibt |
| P1 | 6809 | Level, Dienstumfang, Prüfung der Obermenge |

Die P0-Punkte werden entschieden, bevor größere Teile nach `kernel_common/` wandern. P1-Punkte
dürfen beim Umzug verfeinert werden, aber keine einzelne CPU-Umsetzung entscheidet sie allein.

## 22. Umgesetzter Stand in `kernel_common/` und verifizierte ABI-Grenzen

Die zustandslose Basis- und Kernel-Policy-Schicht in `kernel/kernel_common/` (23 Komponenten) ist
umgesetzt und in 20 Hosttest-Suiten mit je 6 C89/C11-Konfigurationen verifiziert (120 Testläufe,
`-Wall -Wextra -Werror -pedantic`, external, `Q9K_HEADER_ONLY` und `Q9K_NO_STDINT`). Als zentraler
Entkopplungs-Meilenstein kompiliert `kernel/kernel_arm64/build.sh` heute **null** `.c`-Dateien aus
`kernel/kernel_x86/`.

| Baustein | Aufgabe | Nutzer |
|---|---|---|
| `q9k_base` | Typen fester Breite (`Q9K_NO_STDINT`), Dual-Linkage & Mode-Mix-Schutz | 68k, x86, ARM64 |
| `q9k_errno` | Gemeinsame Q9-System-Kernel-Fehlercodes (`Q9K_ERR_*`) | 68k, x86, ARM64 |
| `q9k_endian` | Endian- und alignment-sichere 16-/32-Bit-Lese-/Schreibhelfer | 68k, x86, ARM64 |
| `q9k_modcheck` | 24-Bit-Modul-CRC (`0x800063`) und 16-Bit-Kopfparität | 68k, x86, ARM64 |
| `q9k_string` | Byteweise Speicher-/String-Primitive, Modulnamen-Vergleich, optionale libc-Wrapper | 68k, x86, ARM64 |
| `q9k_arena` | Systemspeicher-Arena (16-Byte-Granularität, Freiliste, Coalescing) | 68k (`round_up`), x86, ARM64 |
| `q9k_module` | Little-Endian-Modulvalidierung und Initialdaten-Relokation | x86, ARM64 |
| `q9k_initmod` | Parser für das Little-Endian-`"init"`-Konfigurationsmodul | x86, ARM64 |
| `q9k_moddir` | Hierarchisches Modulverzeichnis, Suche, Revisions-Ersetzung, Link-Zähler | x86, ARM64 |
| `q9k_ringbuf` | Record-orientierter Ringpuffer (Overwrite/Halt, Lost-Marker) | 68k (bereit für x86/ARM64) |
| `q9k_date` | Kalender- & Julian-Tag-Arithmetik (`Q$Julian`/`Q$Gregor`, begrenzte 32-Bit) | 68k (bereit für x86/ARM64) |
| `q9k_bitmap` | MSB-first-Bitmap-Allokator (`Q$SchBit`/`Q$AllBit`/`Q$DelBit`) | 68k (bereit für x86/ARM64) |
| `q9k_fmt` | Freestanding `printf`/`snprintf`-Formatierer (native Wortbreite) | x86 (bereit für 68k/ARM64) |
| `q9k_time` | Überlauffreie 32-Bit-`1/256`-s-Umrechnung (`floor`/`ceil`) & `Q$Sleep`-Dekodierung | 68k, x86, ARM64 |
| `q9k_sched` | Prioritäts-/Alterungspolitik (`age_step`/`age_capped`) & intrusive `Q9K_QLink`-Queue | 68k, x86, ARM64 |
| `q9k_event` | Signierte 32-Bit-Sättigungsaddition, Bereichs- & Namenshelfer (`Q$Event`) | 68k, x86 (bereit für ARM64) |
| `q9k_sig` | Signal-Klassifizierung, `Q$SigMask`-Schritt, Reservierungsregel & `Q9K_SigQueue` | 68k, x86, ARM64 |
| `q9k_sema` | Semaphor-Zähl-/Zustandstransitionen & `Q9K_QLink`-Semaphor (`Q9K_Sema`, `Q$Sema`) | 68k, x86 (bereit für ARM64) |
| `q9k_alarm` | Countdown-/Zyklusschritt, unsigned wrap-sichere Deadline & Absolutzeit (`Q$Alarm`) | 68k, x86 (bereit für ARM64) |
| `q9k_trace` | 12-Byte-Big-Endian-Trace-Format, Ereignisfilter & `Q9K_RingBuf`-Lost-Formatter | 68k (bereit für x86/ARM64) |
| `q9k_irqtab` | Prioritätsgeordnete `Q$Irq`-Polling-Tabelle, Konfliktregeln & Vektor-Dispatch | x86 (bereit für 68k/ARM64) |
| `q9k_lock` | Kernel-Lock-Zustandsmaschine (`Q$Acqlk`/`Q$Caqlk`/`Q$Rellk`/`Q$Ddlk`) & `Q9K_QLink`-Übergabe | x86 (bereit für 68k/ARM64) |
| `q9k_proc` | Prozesszustände, wrap-sicherer 16-Bit-PID-Allokator, Wait-/Owner-Checks & Speicherblöcke | x86 (bereit für 68k/ARM64) |

### Verifizierte ABI-Grenzen in den Ziel-Adaptern

Die Integration über alle drei Kernel hat echte Architektur-/ABI-Unterschiede bestätigt, die
bewusst in den Ziel-Adaptern bleiben und nicht in `kernel_common/` eingeebnet werden dürfen:

- **Speicher- und Modullayouts:** 68k behält feste RAM-Layouts (`Q9_D_ARENA` bei `$03FC`,
  `Q9_D_MODDIR` bei `$03C`), Big-Endian-`$30`-Byte-Köpfe und 3-Byte-CRC; x86 und ARM64 nutzen
  Little-Endian-`$58`-Byte-Köpfe mit 4-Byte-Prüfsequenz und architekturspezifischen Sync-Wörtern
  (`Q9K_MODULE_SYNC` `0x4AFC` auf x86 vs. `0xFF79` auf ARM64).
- **Fehlercode-Abbildungen:** 68k behält seine Event-Fehlercodes (`0xBD..0xBF`, `0xF8`) sowie
  `Q9M_E_BNAM = 0xCE`, wo sie von x86/ARM64 `Q9K_ERR_EV*` abweichen.
- **Signalcodes:** ARM64 definiert `Q9A_S_KILL = 4` (`kernel_arm64/abi.h`), während 68k und x86
  `Q9K_SIG_KILL = 0` verwenden.
- **Scheduler-Alterung oberhalb `max_age`:** x86 altert schrittweise bis zum Deckel
  (`q9k_sched_age_capped`), ARM64 setzt wartende Hochprioritätsprozesse oberhalb `max_age` auf
  `priority` (`q9k_sched_age_step`), und 68k belässt bereits vorgealterte Hochprioritätsprozesse
  unverändert, sobald `max_age` gesetzt wird.
- **Event-Namensregeln:** 68k vergleicht Event-Namen case-sensitiv (max. 11 druckbare
  Nicht-Leerzeichen, nicht NUL-terminiert); x86 vergleicht NUL-terminierte Namen ASCII
  case-insensitiv (max. 63 Zeichen).

### Nächste Phase

Nach Abstimmung und Merge der offenen ARM64-Pull-Requests:

1. Abbau der letzten `#include "q9x86_*.h"`-Fassaden-Header in `kernel_arm64/`, sodass ARM64
   durchgängig direkt `kernel_common/q9k_*.h` einbindet.
2. Klärung der P0-Architekturentscheidungen (Abschnitt 21) für einheitliche Prozess-/Thread-
   Lebenszyklen, Sperrreihenfolge und `ioman_common/`.
