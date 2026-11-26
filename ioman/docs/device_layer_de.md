# Geräteschicht des 68k-I/O-Managers

Englische Originalfassung: [device_layer.md](device_layer.md)

Ein Name, den kein Backend des Manager-Kerns beansprucht, geht an das Gerät gleichen Namens:
`/term` → Gerät `term`, `/dd/SYS/motd` → Gerät `dd` mit dem Rest `SYS/motd`. Die Geräteschicht
bindet die Module des Geräts, führt die Gerätetabelle und leitet Pfade über den Dateimanager des
Geräts. Quellen: `ioman_68k/q9ioman_68k_module.c`, `_bind.c`, `_devtab.c`, `_pathdesc.c`.

## Module

Alle Werte sind big-endian. Jedes Modul beginnt mit dem Syncwort `$4AFC`, die Modulgröße steht bei
`$04`, der Namensoffset bei `$0C` und Typ/Sprache bei `$12`. Der Manager prüft jeden benutzten Offset
gegen die Modulgröße; ein Modul, das die Prüfung nicht besteht, bekommt `$CD`.

| Modul | Typ | Benutzte Felder |
|---|---:|---|
| Gerätedeskriptor | `$0F` | `$30` Port, `$34` Vektor, `$35` IRQ-Ebene, `$36` IRQ-Priorität, `$37` Gerätemodus, `$38` Namensoffset des Dateimanagers, `$3A` Namensoffset des Treibers, `$3C` Konfigurationsoffset, `$46` Größe der Initialisierungstabelle, die bei `$48` beginnt |
| Treiber | `$0E` | `$30` Offset der Einsprungtabelle, `$38` Größe des statischen Speichers. Tabelle: 7 Worte (init, read, write, getstat, setstat, term, error), jeweils ein Offset vom Modulanfang; 0 = kein Einsprung. Init und term sind Pflicht. |
| Dateimanager | `$0D` | `$30` Offset der Einsprungtabelle. Tabelle: 13 Worte für die Dienste `$83`–`$8F` (Index = Callcode − `$83`), jeweils ein Offset vom Tabellenanfang. |

## Binden

`q9ioman_68k_bind` linkt den Deskriptor (`Q$Link` Typ `$0F00`), dann über die Namen im Deskriptor
den Dateimanager (`$0D00`) und den Treiber (`$0E00`) und prüft alle drei. Bei jedem Fehler gibt es
die bis dahin gelinkten Module wieder frei.

## Gerätetabelle

Die Tabelle liegt im Systemspeicher und wird beim Modulstart angelegt: `M$DevCnt` (`$36`) des
Init-Moduls gibt die Zahl der Einträge; ohne Init-Modul oder mit 0 dort sind es 32, die Vorgabe des
Referenz-I/O-Managers. Jeder Eintrag hat 32 Byte. Dateimanager lesen den Eintrag über den Pfaddeskriptor, deshalb liegen die
ersten Felder fest:

| Offset | Feld |
|---:|---|
| +0 | Treibermodul |
| +4 | statischer Speicher |
| +8 | Gerätedeskriptor |
| +12 | Dateimanagermodul |
| +16 | Benutzerzähler (Wort) |
| +18 | Zustand: FREE, PREPARING, READY (Wort) |
| +20 | Größe der Belegung des statischen Speichers |
| +24..+31 | reserviert |

Der statische Speicher beginnt mit einem Systemteil von 46 Byte: +0 Port, +4 letzter Prozess,
+6 belegender Prozess, +8 zu weckender Prozess, +10 erster offener Pfad auf dem Gerät, +14 reserviert.

### Attach

1. Module binden. Die angeforderten Lese-/Schreibbits müssen vom Gerätemodus erlaubt sein, sonst
   `$CB`.
2. Steht der Deskriptor schon in der Tabelle, werden die Links dieses Attach zurückgegeben. Ein
   READY-Eintrag bekommt einen Benutzer mehr; der Treiber wird nicht erneut initialisiert. Ein Eintrag
   in PREPARING bekommt `$FA` (Gerät belegt).
3. Sonst nimmt der Manager einen freien Eintrag (keiner: `$CC`), markiert ihn PREPARING und belegt den
   statischen Speicher, mindestens 46 Byte (`$CF`, wenn kein Speicher da ist). Er löscht den Speicher,
   trägt den Port ein und ruft den Init-Einsprung des Treibers.
4. Der Eintrag wird nur dann READY mit einem Benutzer, wenn die Treiberinitialisierung gelingt. Bei
   jedem Fehler wird alles in umgekehrter Reihenfolge zurückgenommen (Speicher, Eintrag, Links), und
   das Gerät bleibt unsichtbar.

### Detach

- Bei mehr als einem Benutzer sinkt der Zähler um eins.
- Der letzte Benutzer markiert den Eintrag PREPARING und ruft den Term-Einsprung des Treibers. Bei
  Erfolg gibt der Manager Speicher und Links frei und löscht den Eintrag. Scheitert term, bleibt das
  Gerät mit seinem Benutzer angemeldet, und der Fehler wird zurückgegeben.
- Ein Detach auf einen freien Eintrag bekommt `$E1`.

Jeder offene Dateimanagerpfad hält ein Attach seines Geräts. Ein Gerät mit offenen Pfaden kann
deshalb sein letztes Detach nicht erreichen.

Treibereinsprünge werden mit `A1` = Deskriptor, `A2` = statischer Speicher, `A4` = aktueller Prozess,
`A5` = Rahmen des Aufrufers, `A6` = 0 gerufen.

## Pfade über einen Dateimanager

Systempfade 33–62 (30 Plätze). Jeder Pfad besitzt einen Pfaddeskriptor von 256 Byte:

| Offset | Feld |
|---:|---|
| `$00` | Systempfadnummer (Wort) |
| `$02` | Zugriffsmodus (Byte) |
| `$04` | Eintrag der Gerätetabelle |
| `$08` | aktuelle Prozess-ID (Wort) |
| `$0A` | Registerrahmen des Aufrufers |
| `$0E` | Puffer (Dateimanager) |
| `$12` | Gruppe/Benutzer des Öffnenden |
| `$16` | nächster Pfad auf demselben Gerät |
| `$1A` | Zahl der Benutzer des Pfads (Wort) |
| `$1C` | letzter Prozess (Wort) |
| `$80` | Geräteoptionen, kopiert aus der Initialisierungstabelle des Deskriptors (höchstens 128 Byte) |

**Open/Create:** Platz reservieren, Gerät anmelden (Attach), Pfaddeskriptor belegen und füllen, in die
Pfadliste des Geräts einketten (Kopf bei +10 des statischen Speichers), Open- oder Create-Einsprung des
Dateimanagers rufen. Ein Fehler in einem Schritt nimmt alle Schritte davor zurück.

**Übrige Dienste:** Der Pfaddeskriptor bekommt den aufrufenden Prozess und dessen Rahmen, dann wird
der Einsprung des Dateimanagers für den Callcode gerufen. Ein fehlender Einsprung ergibt `$D0`.

**Close:** Der Benutzerzähler des Pfaddeskriptors wird auf 0 gesetzt, bevor der Close-Einsprung des
Dateimanagers läuft. Danach wird der Deskriptor aus der Pfadliste genommen und freigegeben, und das
Gerät wird abgemeldet (Detach). Das geschieht auch, wenn der Dateimanager einen Fehler liefert; der
Fehler wird weitergegeben.

Dateimanagereinsprünge werden mit `A1` = Pfaddeskriptor, `A4` = aktueller Prozess, `A5` = Rahmen des
Aufrufers, `A6` = 0 gerufen.
