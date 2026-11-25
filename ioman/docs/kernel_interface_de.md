# Kernel-Schnittstelle des 68k-I/O-Managers

Englische Originalfassung: [kernel_interface.md](kernel_interface.md)

Wie der 68k-Kernel und das I/O-Manager-Modul `ioman` zusammenarbeiten. Callcodes, Register und
Layouts gehören zur Q9-Binärschnittstelle: vorhandene 68k-Programme hängen davon ab.

## Start

Der Kernel linkt das Modul `ioman` (Typ Systemmodul, wiedereintrittsfähig, Systemzustand) und ruft
seinen Ausführungseinsprung beim Start einmal auf. Der Einsprung

1. initialisiert den Manager (Pfadtabelle, Backend-Register, Gerätetabelle) und
2. installiert seine Diensteinsprünge mit `Q$SSvc`.

Bei einem Fehler kehrt er mit gesetztem Carry und der Fehlernummer in `D1.w` zurück. `A4` und `A6`
bleiben erhalten.

Die `Q$SSvc`-Tabelle hat eine Zeile je Dienst: die Dienstnummer (Wort), dann der Offset des
Einsprungs relativ zu diesem Wort plus vier (Wort). `$FFFF` beendet die Tabelle.

| Dienst | Callcode | Art |
|---|---:|---|
| `Q$Attach` | `$80` | Gerät |
| `Q$Detach` | `$81` | Gerät |
| `Q$Create` | `$83` | Name |
| `Q$Open` | `$84` | Name |
| `Q$Seek` | `$88` | Pfad |
| `Q$Read` | `$89` | Pfad |
| `Q$Write` | `$8A` | Pfad |
| `Q$ReadLn` | `$8B` | Pfad |
| `Q$WritLn` | `$8C` | Pfad |
| `Q$GetStt` | `$8D` | Pfad |
| `Q$SetStt` | `$8E` | Pfad |
| `Q$Close` | `$8F` | Pfad |

`Q$MakDir` (`$85`), `Q$ChgDir` (`$86`), `Q$Delete` (`$87`) und `Q$Dup` (`$82`) bearbeitet noch der
Kernel (siehe [status_de.md](status_de.md)).

## Registerrahmen

Jeder Diensteinsprung wird mit `A5` auf dem Registerrahmen des Aufrufers (72 Byte) gerufen. Der
Manager liest seine Argumente aus dem Rahmen und schreibt seine Ergebnisse dorthin zurück; der Kernel
stellt die Register des Aufrufers aus dem Rahmen wieder her.

| Offset | Register | Offset | Register |
|---:|---|---:|---|
| `$00` | D0 | `$20` | A0 |
| `$04` | D1 | `$24` | A1 |
| `$08` | D2 | `$28` | A2 |
| `$0C` | D3 | `$2C` | A3 |
| `$10` | D4 | `$30` | A4 |
| `$14` | D5 | `$34` | A5 |
| `$18` | D6 | `$3C` | A7 |
| `$1C` | D7 | `$40` | SR (Wort), `$42` PC (Langwort), `$46` Format (Wort) |

Fehler: Carry gesetzt, Fehlernummer in `D1.w`. Erfolg: Carry gelöscht.

## Register je Dienst

| Dienst | Eingabe | Ausgabe |
|---|---|---|
| `Q$Create`, `Q$Open` | `D0.b` Zugriffsmodus, `A0` Pfadname | `D0.w` Pfadnummer, `A0` hinter dem Namen |
| `Q$Read`, `Q$Write` | `D0.w` Pfad, `D1.l` Byteanzahl, `A0` Puffer | `D1.l` übertragene Byte |
| `Q$ReadLn`, `Q$WritLn` | `D0.w` Pfad, `D1.l` Puffergröße bzw. Länge, `A0` Puffer | `D1.l` übertragene Byte (mit CR) |
| `Q$Seek` | `D0.w` Pfad, `D1.l` Position | keine |
| `Q$GetStt`, `Q$SetStt` | `D0.w` Pfad, `D1.w` Statuscode, weitere Register je Code | je Code |
| `Q$Close` | `D0.w` Pfad | keine |
| `Q$Attach` | `D0.b` Zugriffsmodus, `A0` Gerätename | `A2` Eintrag der Gerätetabelle |
| `Q$Detach` | `A2` Eintrag der Gerätetabelle | keine |

Der Zugriffsmodus trägt Lesen (Bit 0) und Schreiben (Bit 1). Modus 0 gilt als Lesen und Schreiben.
Auf Backend-Pfaden weist der Manager `Q$Read`/`Q$ReadLn` ohne Lesezugriff und `Q$Write`/`Q$WritLn`
ohne Schreibzugriff ab (Fehler `$CB`). Auf Dateimanagerpfaden prüft der Dateimanager den Modus selbst.

Pfadnamen werden bis 256 Byte gelesen. Der Manager kopiert keine Daten: Pufferadressen gehen
unverändert an Backend oder Dateimanager. Nulladressen und Bereiche, die über das Ende des
32-Bit-Adressraums laufen, werden abgewiesen; Abbildung und Zugriffsrechte werden nicht geprüft.

## Pfadnummern

Ein Programm sieht **Prozesspfadnummern** 0–31, den Index in die Pfadtabelle seines
Prozessdeskriptors (`$168`, 32 Worte). Der Manager hat eigene **Systempfadnummern**:

| Systempfade | Bedient von |
|---|---|
| 1–32 | dem CPU-neutralen Manager-Kern (Backends wie `/q9t`) |
| 33–62 | Dateimanagermodulen (SCF, RBF, …) über die Geräteschicht |

- **Open/Create:** Nach einem erfolgreichen Aufruf trägt der Manager seine Systempfadnummer in das
  erste freie Wort der Prozesspfadtabelle ein. Der Aufrufer bekommt den Index dieses Worts in `D0.w`.
  Ist kein Wort frei, wird der neue Pfad wieder geschlossen, und der Aufruf scheitert mit `$C8`.
- Der Kernel markiert ein Wort, das dem Manager gehört, mit **Bit 15**. Alle Pfaddienste auf einem
  solchen Wort leitet er an den Manager.
- **Pfaddienste:** Der Einsprung übersetzt die Prozessnummer in `D0.w` des Rahmens in die
  Systemnummer (Wort ohne Bit 15), ruft den C-Dispatcher und stellt danach die Nummer des Aufrufers
  wieder her. Ein leeres Wort oder eine Nummer ab 32 ergibt `$C9`.
- **Close:** Ein erfolgreiches Close löscht das Wort der Prozesspfadtabelle.
- **Prozessende:** Der Kernel schließt jeden markierten Pfad des Prozesses über `Q$Close`.

## C-Aufruf aus Assembler

- Der C-Code wird PC-relativ gerufen (`bsr`). Ein absolutes `jsr` spränge auf den nicht relozierten
  Offset im Modul.
- QCC legt die Argumente in Parameterreihenfolge auf den Stack. Für `f(callcode, frame)` legt der
  Assembler zuerst `callcode`, dann `frame` ab; in der Funktion liegt der letzte Parameter bei
  `8(a5)`.
- `D2`–`D7` überstehen einen C-Aufruf, `A1` nicht.
- Sprünge zwischen den Dateien des Moduls sind 16 Bit breit. Die Linkreihenfolge im `Makefile` hält
  alle Ziele in Reichweite.

## Fehlernummern

| Nummer | Name | Bedeutung |
|---:|---|---|
| `$C8` | `Q9_ERR_PTHFUL` | Pfadtabelle voll |
| `$C9` | `Q9_ERR_BPNUM` | ungültige Pfadnummer |
| `$CB` | `Q9_ERR_BMODE` | Zugriffsmodus nicht erlaubt |
| `$CC` | `Q9_ERR_DEVOVF` | Gerätetabelle voll |
| `$CD` | `Q9_ERR_BMID` | ungültiges Modul (Sync, Typ oder Aufbau) |
| `$CF` | `Q9_ERR_MEMFUL` | kein Speicher |
| `$D0` | `Q9_ERR_UNKSVC` | unbekannter oder nicht unterstützter Dienst |
| `$DD` | `Q9_ERR_MNF` | Modul oder Gerät nicht gefunden |
| `$E1` | `Q9_ERR_PARAM` | ungültiger Parameter |
| `$FA` | `Q9_ERR_DEVBSY` | Gerät belegt |

Fehler eines Backends, eines Dateimanagers oder eines Treibers werden unverändert weitergegeben.
