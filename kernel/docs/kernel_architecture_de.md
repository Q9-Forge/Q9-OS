# Q9-Kernelarchitektur und interne ABI

Englische Fassung: [kernel_architecture.md](kernel_architecture.md)

Stand: Entwurf 0.1 zur Durchsicht. **MUSS**, **DARF NICHT**, **SOLLTE** und **KANN** sind
verbindlich; **offen** kennzeichnet, was noch zu entscheiden ist.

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

## 5. Typen und Fehler

Die erste Umsetzung unterstützt 32-Bit-Ziele, ohne von der Breite von `long` oder Zeigern auf
dem Host abzuhängen. Virtuelle und physische Adressen, Moduloffsets, Größen, Ticks, Objekt-IDs
und `q9_status_t` sind eigene Typen; ihre Breiten werden beim Übersetzen geprüft. Gespeicherte
Formate werden mit expliziten, endian-sicheren Lese- und Schreibfunktionen behandelt;
Common-Zeiger werden nie als physische, Modul- oder Benutzeradressen gespeichert.

Common liefert `Q9_OK` oder interne `Q9_ERR_*`-Werte aus einem zielneutralen Statusraum. Jeder
ABI-Adapter bildet sie ausdrücklich auf die äußeren Fehlernummern ab. Der erste Satz umfasst
ungültiges Argument oder ungültige Adresse, Speicher- oder Ressourcenmangel, nicht gefunden,
existiert, belegt, keine Berechtigung, nicht unterstützt, Zeitüberschreitung, unterbrochen,
beschädigt, würde blockieren und unbekannter Dienst.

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

6809, 68k und x86 behalten getrennte Parser und Lader, die neutrale Metadaten liefern. Jeder
Parser prüft Sync-Bytes, Mindestkopf, Grenzen, Offsetrechnung, Parität und CRC, Namen,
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

### 18.1 RAM-Erkennung durch den Bootloader (alle Ports)

Jeder Port MUSS die anfänglich freien RAM-Blöcke vom Bootloader erhalten. Der Loader
übernimmt die plattformspezifische Erkennung und sichere Prüfung, lädt Q9Boot und zieht
alle belegten Bereiche ab. Firmwaretabellen, Hardwarekonfiguration und begrenzte RAM-Tests
sind mögliche Verfahren; beliebige Adressen dürfen nicht durch Schreibproben untersucht
werden. Physische Speicheraliase dürfen nicht mehrfach gezählt werden.

Die Übergabe MUSS versioniert und begrenzt sein und explizite Datensatzgrößen sowie eine
Blockanzahl enthalten. Jeder Block beschreibt physische Basisadresse, Länge in Bytes,
Zugriffseigenschaften und Lebensdauer: sofort frei oder erst nach einem definierten
Übergabeschritt freigebbar. Byteadressierbarer RAM und Speicher mit eingeschränkten
Zugriffen müssen unterschieden werden. Die Adressdarstellung muss den physischen
Adressraum des Ziels unabhängig von Host-Zeiger- und long-Breite abdecken.

Firmware- und Gerätereservierungen, geladene Kernel- und Bootmodule, aktive Stacks,
Seitentabellen und noch benötigte Übergabedaten dürfen nicht als frei gemeldet werden.
Der Loader erhält die Übergabe, bis der Kernel sie kopiert oder verarbeitet hat.
Rückgewinnbarer Speicher wird erst freigegeben, wenn weder Ausführung noch lebende
Referenzen von ihm abhängen.

Der Kernel prüft Grenzen, Überläufe, Ausrichtung, Überschneidungen und unterstützte
Eigenschaften und initialisiert daraus seinen Allokator. Er DARF NICHT selbst weiteren
RAM suchen oder stillschweigend auf eine feste Board-Speicherkarte zurückfallen.
Gemeinsame Prüf- und Reservierungsregeln SOLLTEN eine gemeinsame Implementierung haben.

Das gemeinsame bytekodierte v1-Format und seine Prüfung stehen in
`kernel_common/boot_memory.h`. x86 normalisiert Multiboot vor KernelMain,
ARM64 verwendet Boot-Environment-ABI 2 und ESP32 liest RBF Q9Boot vor dem
Kerneleinsprung. Die Kompatibilitätsstufe für das bestehende 68k-ROM läuft
vor CInit und ist weiterhin mit dem Kernel verpackt. Einzelheiten stehen in
`kernel_common/README.md` und der englischen Architekturbeschreibung.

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
Objekte, hält 68k bootfähig und baut und bootet am Ende den x86-Kernel.

Reihenfolge:

1. Common-Typen, Statuswerte, undurchsichtige Objekte.
2. Port-Header um die bestehenden 68k-Routinen.
3. Dienst- und Fehlermatrix über die ABIs.
4. Neutrale Modulmetadaten und Parsergrenzen.
5. Common-Hilfen mit geringem Risiko.
6. Endgültige Prozess-/Thread- und Sperrentscheidungen.
7. Scheduler und Wartezustände nach Common.
8. MMU-Politik des Init-Moduls.
9. x86-Adapter und -Port.
10. Weitere CPUs, Buddy-Allokator, vielleicht SMP.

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

## 22. Kandidaten für kernel_common

Teile, die es in beiden Kerneln gibt. Welche Fassung die Grundlage ist, wird je Teil gemeinsam
entschieden; bis dahin wird nichts doppelt übertragen.

| 68k-Teil | Aufgabe | x86-Gegenstück |
|---|---|---|
| `arena` | Systemspeicher, Freiliste | `q9x86_arena` |
| `sysmem`, `mem` | `Q$SRqMem`/`Q$SRtMem`, Prozessspeicher | `q9x86_arena`, `q9x86_svc` |
| `alarm` | Alarme | `q9x86_alarm` |
| `event` | Ereignisse | `q9x86_event` |
| `sema` | Semaphore | `q9x86_sema` |
| `sched`, `procsleep` | Warteschlangen, Schlafen, Aufwecken | `q9x86_sched` |
| `moddir`, `modsearch` | Moduldirectory, Suche | `q9x86_moddir`, `q9x86_mdnode` |
| `modcheck` | Modulkopf und Prüfsumme | `q9x86_modcheck` |
| `initext` | Init-Modul, Erweiterungsmodule | `q9x86_initmod` |
| `procapi`, `procend`, `nproc`, `chain` | Fork, Exit, Wait, Chain | `q9x86_proc`, `q9x86_task`, `q9x86_load` |
| `debug`, `trace`, `ringbuf` | Diagnoseausgabe | `q9x86_debug`, `q9x86_fmt` |
