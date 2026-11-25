# Debug-Konzept des 68k-Kernels

Englische Originalfassung: [DEBUG_CONCEPT.md](DEBUG_CONCEPT.md)

Ziel: Fehler im Kernel und im Zusammenspiel mit externen Modulen (I/O-Manager, Dateimanager,
C-Bibliothek, Shell) werden **gemessen** statt erraten. Ausgaben, die früher jedes Mal in eine
Wegwerfkopie des Kernels eingebaut wurden (Folge der Dienstaufrufe, Register bei Ein- und Austritt,
Werte beim Stacküberlauf), stehen als feste, abschaltbare Werkzeuge bereit.

## 1. Kernelvarianten

| Variante | Inhalt |
|---|---|
| **development** | alle Debug-Maßnahmen dieses Dokuments, Testprozesse und Diagnosen |
| **atomic** | nur der Kernel; kein Debug-Code, keine Testprozesse, keine Laufzeitkosten |

Ein Schalter in `build.sh` (`Q9M_KERNEL_VARIANT=development|atomic`) steuert beide Sprachen:

- **C:** `-dQ9M_DEBUG` (zusätzlich zu `-dQ9M_KERNEL_DEVELOPMENT`), im Code `#ifdef Q9M_DEBUG`.
- **Assembler:** r68 kennt kein `#ifdef`, aber `ifne`/`ifeq` auf Symbole; `build.sh` setzt das Symbol
  von außen (`r68 -a=Q9M_DEBUG`), im Code `ifne Q9M_DEBUG` … `endc`.

Unter diesem Schalter stehen Testprozesse und Marker, der Race-Ring, die Rahmenprüfung im
Timer-Interrupt, die Speicherspur und die verstreuten Trace-Zellen.

## 2. Trace der Dienstaufrufe

### 2.1 Was aufgezeichnet wird

| Ereignis | Wann | Inhalt |
|---|---|---|
| **Eintritt** | Dispatcher, vor dem Handler | Callcode, Prozess, Benutzer, Tiefe, Parameter |
| **Rückkehr** | Dispatcher, nach dem Handler | Ergebnis (Carry, Fehlercode), Ausgabewerte |
| **interner Eintritt / Rückkehr** | Makro `Q9M_TRACE_FN` in Kernelfunktionen | Funktions-ID, bis zu zwei Werte |

**Tiefe:** Verschachtelte Aufrufe (Dienstaufrufe des I/O-Managers innerhalb von `Q$Load`, Nachladen
in `Q$Fork`, interne Funktionen) tragen ihre Tiefe und werden in der Anzeige eingerückt. Der
Konfigurationsaufruf selbst (2.4) wird nie aufgezeichnet.

### 2.2 Kompaktes Satzformat

Der Kernel speichert **binär und knapp**; erst das Werkzeug expandiert und formatiert. Sätze variabler
Länge, big-endian, auf 2 Byte ausgerichtet (siehe `q9m68k_trace.h`):

| Offset | Größe | Feld |
|---|---|---|
| +0 | 1 | Satztyp: 1 Eintritt, 2 Rückkehr, 3 interner Eintritt, 4 interne Rückkehr, 5 verlorene Sätze, 6 Prozessinfo, 7 Zeitbasis |
| +1 | 1 | Satzlänge in Byte (einschließlich Kopf) |
| +2 | 1 | Callcode oder Funktions-ID |
| +3 | 1 | Bits 0–3 Tiefe, Bit 4 Carry (Rückkehr), Bit 5 Satz gekürzt |
| +4 | 2 | Prozess-ID |
| +6 | 4 | Tickzähler seit dem Boot |
| +10 | 2 | Feinzeit innerhalb des Ticks |
| +12 | n | Nutzdaten nach Satztyp und Detailstufe |

- Ab **Detailstufe 2** tragen Eintritts- und Rückkehrsätze `D0, D1, D2, A0, A1` des Aufrufers
  (Eingaben bzw. Ausgaben) und bei Aufrufen mit Namensparameter den Namen (bis zu 15 Zeichen; der
  Zeiger allein wäre später wertlos; Kürzung setzt Bit 5).
- **Zeit:** Jeder Eintritts- und Rückkehrsatz trägt den vollen Tickzähler (100 Ticks pro Sekunde, der
  32-Bit-Zähler reicht für mehr als 497 Tage). Ein Zeitbasissatz (Typ 7) setzt Ticks in Beziehung zu
  Datum und Uhrzeit.
- **Benutzer:** Ein Satz Typ 6 wird geschrieben, wenn ein Prozess zum ersten Mal auftaucht, und bei
  `Q$Fork`.
- **Verlorene Sätze:** Gehen Sätze verloren, wird ein Satz Typ 5 mit ihrer Anzahl eingefügt.

### 2.3 Filter

Alle Filter wirken vor dem Speichern (der Puffer bleibt für das Wesentliche frei) und lassen sich
kombinieren:

| Filter | Form |
|---|---|
| **Dienstaufrufe** | Bitmaske über alle **256** Callcodes, jeder einzeln an/aus |
| **interne Funktionen** | eigene Bitmaske über die Funktions-IDs |
| **Prozess** | Prozess-ID, 0 = alle |
| **Benutzer** | Gruppe.Benutzer, 0 = alle |
| **Pfad** | prozesslokale Pfadnummer (aus `D0.w` der I/O-Aufrufe) |
| **Datei** | Datei-ID (Gerät + Sektor des Dateideskriptors); noch nicht umgesetzt |
| **nur Fehler** | nur Rückkehr mit gesetztem Carry |
| **Detailstufe** | 1: Code/Prozess/Ergebnis, 2: + Register und Name, 3: + interne Funktionen |

### 2.4 Konfigurationsaufruf `Q$Q9Dbg` (`$7F`)

Ein Callcode mit Unterfunktionen. `$7F` liegt weit weg von den Standard-Dienstcodes (sie enden unter
`$71`; die I/O-Aufrufe beginnen bei `$80`).

| `D0.w` | Unterfunktion | Eingabe |
|---|---|---|
| 0 | Version/Fähigkeiten | – (Ausgabe: Version, Puffergröße, Satzzähler) |
| 1 | Trace an/aus | `D1` = 0/1 |
| 2 | Dienstaufruf-Maske setzen | `A0` = 32-Byte-Maske |
| 3 | Dienstaufruf-Maske lesen | `A0` = Ziel, 32 Byte |
| 4 | Filter setzen | `D1` = Filterart, `D2` = Wert |
| 5 | Detailstufe/Modus setzen | `D1` = Stufe, `D2` = Ausgabe Puffer/Konsole/beides, Überschreiben/Anhalten |
| 6 | Ringpuffer lesen | `D3` = Puffernummer (Trace = 0), `D1` = ab Satz, `D2` = max. Byte, `A0` = Ziel (Ausgabe: gelesene Byte, nächster Satz, verlorene Sätze) |
| 7 | Ringpuffer leeren | `D3` = Puffernummer |
| 8 | Maske der internen Funktionen setzen | `A0` = Maske |

Im **atomic**-Kernel ist der Callcode nicht registriert (Fehler „unbekannter Dienst“). Der C-Header
`q9m68k_dbg.h` enthält die Schnittstelle der Kernelseite.

### 2.5 Ausgabe

- **Ringpuffer** (Standard): kompakt, verändert das Zeitverhalten kaum.
- **Konsole** (zuschaltbar, auch beides): eine Kurzzeile je Satz direkt auf den UART; sofort sichtbar,
  aber mit der Programmausgabe gemischt und langsamer.
- **Auslesen** über `Q$Q9Dbg` Unterfunktion 6. Der Emulator kann den Puffer auch direkt aus dem
  Speicher lesen, selbst nach einem Absturz.

### 2.6 Werkzeuge

- **`trace`** (Programm, `tests/modules/trace.a`, reiner Assembler, damit es auch läuft, wenn die
  C-Laufzeit das Problem ist): `trace on|off|clear|show`, `trace mask +Q$Open -Q$SRqMem`,
  `trace filter pid=7`, `trace filter user=0.5`, `trace filter path=3`, `trace filter error=on`,
  `trace filter detail=3`. Beim Anzeigen schaltet es den Trace zuerst aus (das Lesen schreibt selbst
  über `Q$WritLn`). Läuft auch aus einer `startup`-Datei.
- **Host-Dekoder** `tools/q9trace_decode.py <dump>`: dekodiert den Puffer aus einem Emulator-Dump oder
  einem rohen Binär-Dump. Standardmäßig bilden Eintritt und Rückkehr eines Aufrufs eine Zeile mit
  Name, erkannten Parametern, Ergebnis und Dauer; `--events` zeigt sie getrennt, `--regs` ergänzt die
  Rohregister. Filter: `--last N`, `--pid P`, `--code +Q$Open -Q$ID`, `--err`, `--name TEXT`.
- **Regression:** `tools/q9dbg_version_probe_test.sh` prüft Unterfunktion 0, die Trace-Probe und einen
  Satz der Detailstufe 2 (`Q$PrsNam` mit `A0` und dem Namen `ioman`) im Emulator; die Hosttests
  `test_q9m68k_dbg.c` und `test_q9m68k_dbg_live.c` prüfen Satzformat, Ringpuffer und Filter.

### 2.7 Ringpuffer als allgemeiner Baustein

Der Trace-Puffer ist der erste von mehreren Ringpuffern; spätere können als **interne Pipes** dienen
(z. B. ein Systemereignisprotokoll, das ein Programm liest). Der Ringpuffer ist deshalb ein eigener
Baustein (`q9m68k_ringbuf.c`), der Trace seine erste Instanz:

| Eigenschaft | Bedeutung |
|---|---|
| Kennung | Nummer und Name (`0 = trace`) |
| Größe | in Byte, beim Anlegen festgelegt |
| satzorientiert | Sätze variabler Länge mit Längenfeld; nie halbe Sätze lesen |
| Modus | überschreiben (neueste behalten) oder anhalten wenn voll (älteste behalten) |
| Zähler | geschriebene Sätze, verlorene Sätze, Lesestand |

Im Überschreiben-Modus wandert der Lesezeiger mit den verworfenen Sätzen, und an der neuen
Leseposition steht ein Verlust-Marker-Satz. Jetzt gibt es einen fest im Kernel angelegten Puffer;
Lesen, Leeren und Modus laufen schon über die Puffernummer. Später: Puffer zur Laufzeit oder beim
Boot über das Init-Modul anlegen, Lesen und Schreiben aus Programmen über einen kleinen Dateimanager,
blockierende Leser.

## 3. Register-Erhaltungsprüfung

Nur im development-Kernel. Bei jedem Dienstaufruf merkt sich der Dispatcher die Register, die der
Aufrufer unverändert zurückbekommen muss (`D2`–`D7`, `A2`–`A6`, abzüglich der dokumentierten
Ausgaben des Aufrufs, `Q9M_RegChkExempt`), und vergleicht sie bei der Rückkehr. Eine Abweichung gibt
`!R c=<Callcode> <Reg> <vorher> <nachher>` aus (höchstens 32 Meldungen). Der Login-Test scheitert an
jeder Meldung.

## 4. Weitere Prüfungen im development-Kernel

- **Stackwächter je Prozess:** Wächterwerte am unteren Ende des Stackblocks, Erkennung des Überlaufs
  (Hosttest `test_q9m68k_firstproc.c`).
- **Speicherspur:** jede Belegung und Freigabe als Konsolenzeile (`M A`, `M F`) und je Prozessende die
  Ressourcenzeile `M R` (Summe der Modul-Links, Verzeichniseinträge, Trap-Slots); `tools/leak_test.sh`
  wertet sie aus.
- **Regression mit einem Kommando:** `tools/kernel_regress.sh`.

## 5. Debugger im Emulator

### 5.1 Ziele

1. Jede Adresse in Spur, Dump und Debugger **symbolisch** zeigen (`Q9M_IRQDispatch+$E6`,
   `ioman+$1560`).
2. Haltepunkte, Einzelschritt, Register und Speicher im laufenden Emulator.
3. **Quelltext-Debugging:** Adresse ↔ `datei.c:Zeile`, Haltepunkt auf eine Zeile, Einzelschritt pro
   Zeile.
4. Systemsichten: Prozesse, Modulverzeichnis, Pfade, Trace-Puffer.

### 5.2 Symbole

- **Kernel:** `l68 -s=<datei>` schreibt `Name COD Offset` für alle globalen Symbole (auch
  Assembler-Labels). Laufzeitadresse = Ladeadresse des Kernels (aus der Bootliste) + Offset.
  `static`-Funktionen fehlen in der Karte und werden dem vorangehenden Symbol zugeschlagen.
- **Eigene Module** (forkchild, trace, später C-Programme): der Bau schreibt ebenfalls eine Linkkarte
  (`trace.map`); der Name der Ausgabedatei bleibt genau `trace`, damit Layout und modulrelative
  Offsets zum geladenen Modul passen.
- **Module anderer Hersteller:** lesbare Linkkarten (`.map`) oder Symbolmodule (`.stb`) der
  Werkzeugkette, geprüft gegen die CRC des geladenen Moduls.
- **Zuordnung zur Laufzeit:** Der Emulator liest das Modulverzeichnis ab `Q9M_MODDIR_HEAD_ADDR`, prüft
  Syncwort, Größe und Namen und ordnet den PC der echten Kopfadresse zu (mit A3 oder dem Deskriptor als
  Hinweis für private Prozesskopien).
- **Quellzeilen:** `<modul>.lines` enthält die Ausgabe von
  `q9rof_lines.py --base 0 --module-offset <psect> --format flux`; der Emulator addiert zur Laufzeit die
  Kopfadresse des Moduls.

### 5.3 Quelltext-Debugging

- `xcc -g` reicht Debuginformation an Compiler und Backend weiter und lässt beide Optimierer weg; der
  Code wird größer und anders (ein Codestück je Anweisung), wie bei Debug-Bauten üblich.
- Die Zeileninformation steht in einem eigenen **Debug-Abschnitt** der ROF-Datei, direkt hinter Code
  und initialisierten Daten. Kopf: 4 Byte (`$00000106`), danach Sätze:
  - **Art 2, Symbol:** `[00 02][Langwort Wert][Text\0]`, Text im stabs-Stil (`int:t1` Typ,
    `Name:F..` globale Funktion mit Codeoffset, `name:f..` statische Funktion, `year:p7` Parameter,
    `a:l7` lokale Variable, `datei.c:SC:<zeit>` Quelldatei). Parameter und lokale Variablen haben ein
    Zusatzbyte vor dem Wert und den Abstand zu A5 als Wert.
  - **Art 1, Zeile:** `[00 01][Langwort Codeoffset][Langwort (Zeile<<12)|Spalte]`.
  - **Art 3 / 4:** Blockanfang/-ende mit Codeoffset.
  `tools/q9rof_lines.py` liest die Arten 1 und 2 und gibt `offset datei:zeile:spalte` aus; mit `--base`
  die Laufzeitadresse, mit `--module-offset` den Offset des Codesegments im gelinkten Kernel, mit
  `--symbols` die nächste Funktion der Linkkarte, mit `--end-module-offset` eine Endmarke (`!:0:0`),
  damit die Zeilenkarte nicht in nicht instrumentierten Laufzeitcode hineinläuft.
- **Der ganze Kernel mit `-g` geht nicht** (etwa 40 % mehr Code, Sprünge außer Reichweite). Der
  Bauschalter `Q9M_SRCDEBUG="q9m68k_date.c ..."` übersetzt nur die genannten Dateien mit `-g`.
- **Fernaufrufe:** Aufrufe aus `q9m68k_entry.a` in C benutzen das registerneutrale Makro `Q9M_FARCALL`
  (PC-relativ über eine Labeldifferenz, die der Linker auflöst); `tools/q9_farcall_check.py` weist im
  Bau jeden `bsr` auf eine C-Funktion ab.
- **C-Compiler QCC:** Quellzeilen brauchen die Ortsangabe durch die ganze Kette (Zeilenmarken des
  Präprozessors, IR, Backend, Objektdatei); noch nicht umgesetzt.

### 5.4 Debugger-Kern

- **Monitor im Emulator:** PC-Haltepunkt, Watchpoint, Einzelschritt, Register- und Stack-Dump.
- **GDB Remote Serial Protocol:** optionaler Stub im Emulator, nur an 127.0.0.1 gebunden
  (`target remote localhost:1234`): Register, Speicher, Software-Haltepunkte, Continue, Einzelschritt,
  vCont, No-Ack-Modus, Ctrl-C. Symbole und Quellzeilen wurden live mit PCs in privaten Prozesskopien
  geladener Module geprüft.

## 6. Offene Punkte

- Feinzeit: welches Timer-Register des Boards den Restzählerstand liefert und in welcher Einheit.
- Funktions-IDs für interne Aufrufe: eine Tabelle im Repository, damit Kernel und Werkzeug
  übereinstimmen.
- Dateifilter: der genaue Statusaufruf des Dateimanagers, der den Sektor des Dateideskriptors liefert.
- Beschreibungstabelle je Callcode aus einer Quelle für Kernel und Werkzeug.
- Zeitverhalten: Konsolenausgabe verändert das Zeitverhalten stark; für Zeitfehler nur den Ringpuffer
  verwenden.
- Testboot (`Q9M_BOOT=test`): die Register-Prüfung meldet `D2`-Änderungen von `Q$Q9Dbg` (die
  Unterfunktionen liefern Werte in `D2`); `Q9M_RegChkExempt` sollte sie aufführen.
