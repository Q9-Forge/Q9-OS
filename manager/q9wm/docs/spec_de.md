# q9wm: Spezifikation

Englische Fassung: [spec.md](spec.md)

Verhalten und Schnittstellen des Fenster-Dateimanagers `q9wm`. Der Code von q9wm entsteht nach
diesem Dokument. Statuscodes, Parameterblöcke, Fehlernummern und alle Offsets unten gehören zur
vorhandenen Grafikschnittstelle des Q9-Systems und bleiben **binär kompatibel**, damit der
Grafiktreiber und vorhandene Programme weiterlaufen. Alle Werte sind Big-Endian (68k). Offsets
sind hexadezimal.

## 1. Begriffe

| Begriff | Bedeutung |
| --- | --- |
| Gerätestatik | statischer Speicher des Grafikgeräts, gemeinsam von Treiber und q9wm benutzt |
| Bitmap | ein Bildschirmfenster, vom Grafiktreiber angelegt |
| Bitmap-Block | Speicher einer Bitmap; beginnt mit demselben Terminalteil wie die Gerätestatik (Abschnitt 6.2), danach der Bitmap-Deskriptor |
| Konsolenpfad | `/<dev>`: Eingabe von der Tastatur, Ausgabe auf das Tastatur-Terminal |
| Bitmap-Pfad | `/<dev>/<bitmap>`: Ein- und Ausgabe über den Grafiktreiber |
| Verzeichnispfad | `/<dev>` im Verzeichnismodus geöffnet: ein Eintrag je Bitmap |
| Ziel | der Bitmap-Block eines Bitmap-Pfads, sonst die Gerätestatik |
| Tastaturgerät | ein Zeichengerät, das `q9kbd` öffnet und mit `QSS_KbdPath` übergibt; seine Tasten gehen an das Fenster mit dem Fokus |

## 2. Einsprünge

q9wm ist ein Dateimanager mit den üblichen 13 Einsprüngen. Die Register sind wie bei jedem
Manager belegt (`A1` Pfaddeskriptor, `A4` Prozess, `A5` Registerrahmen des Aufrufers, `A6`
Systemglobale). Fehler kommen mit gesetztem Carry und dem Code in `D1.w` zurück. Parameter und
Ergebnisse sind die Register des Aufrufers in seinem Rahmen, geschrieben `cD0`, `cD1`, `cD2`,
`cD3`, `cA0`.

| Einsprung | Verhalten |
| --- | --- |
| Create, Open | Abschnitt 3 |
| MakDir, ChgDir | `QErr$BPNam` |
| Delete | `QErr$BMode` |
| Seek | ohne Wirkung, kein Fehler |
| Read | Bitmap- oder Konsolenpfad: Rohdaten (4.1); Verzeichnispfad: Verzeichniseinträge (4.3) |
| ReadLn | Zeileneingabe mit Editierung (4.2) |
| Write | Rohausgabe (5) |
| WritLn | formatierte Ausgabe (5) |
| GetStat | Abschnitt 7 |
| SetStat | Abschnitt 8 |
| Close | Abschnitt 3.4 |

## 3. Pfade

### 3.1 Namensregeln

- Das erste Element ist der Gerätename; `Q$PrsNam` prüft ihn.
- Folgt ein `/`, ist das nächste Element der Bitmap-Name. Er hat höchstens 28 Zeichen und muss
  die Pfadliste beenden (danach CR, Leerzeichen oder NUL); sonst `QErr$BNam`.
- Bitmap-Namen werden ohne Rücksicht auf Groß- und Kleinschreibung verglichen (ASCII-Buchstaben).

### 3.2 Bitmap-Pfad öffnen

1. Den Namen in der Bitmaptabelle (6.3) suchen; nicht gefunden: `QErr$BmNotFound`.
2. Den Pfaddeskriptor füllen (6.1): Bitmap-Index, Bitmap-Block, Attribute, Eigentümer,
   Erstellungsdatum und -zeit, Größe = (Spalten × Bits je Pixel / 8) × Zeilen.
3. Einen Puffer von 256 Byte anlegen (`PD_BUF`).
4. Den Seitenzeilenzähler des Bitmap-Blocks auf `PD_PAG` setzen.
5. SetStat `QSS_Open` an den Treiber; `QErr$UnkSvc` ist kein Fehler.

Den Zugriffsmodus prüft q9wm bei einem Bitmap-Pfad nicht.

### 3.3 Das Gerät öffnen

- Verzeichnismodus: Puffer anlegen, Verzeichnisindex 0, Bitmap-Index -1, Bitmap-Block 0. Der
  Treiber wird nicht aufgerufen.
- Sonst muss der Modus Lesen oder Schreiben enthalten (sonst `QErr$BMode`). Bitmap-Index -1,
  Bitmap-Block 0, Puffer wie oben, Seitenzeilenzähler der Gerätestatik auf `PD_PAG`,
  `QSS_Open` an den Treiber wie in 3.2.

### 3.4 Close

1. Hat der Prozess den Pfad nicht mehr in seiner Pfadtabelle: SetStat `QSS_Relea` und
   `QSS_Close` an den Treiber (`QErr$UnkSvc` ist kein Fehler). Danach wird der Besitz des Ziels
   und des Echogeräts (falls vorhanden) weitergegeben: Gehört es dem Prozess (`V_LPRC`), wird der
   Elternprozess Eigentümer, wenn der Pfad geerbt war (`PD_COUNT` > 0) und der Elternprozess ihn
   noch hat; sonst wird der Eigentümer 0.
2. Ist kein anderer Benutzer mehr da (`PD_COUNT` = 0), wird der Puffer freigegeben.

### 3.5 Das Ziel belegen

Read, ReadLn, Write und WritLn belegen zuerst das Ziel, so wie scf sein Gerät:

- `V_BUSY` = 0: belegen (`V_BUSY` = `V_LPRC` = eigener Prozess) und die Sonderzeichen des Pfads
  (Pause, Interrupt, Quit, X-ON, X-OFF) nach `V_PCHR`, `V_INTR`, `V_QUIT`, `V_XON`, `V_XOFF` des
  Ziels kopieren, wo die Tastatureingabe (Abschnitt 9) sie findet.
- Vom eigenen Prozess belegt: nichts zu tun.
- Von einem anderen Prozess belegt: Was der eigene Prozess hält, freigeben, mit `Q$IOQu` auf
  diesen Prozess warten, dann von vorn. Kommt dabei ein Signal, endet der Aufruf mit dem
  Signalcode als Fehler.

Am Ende des Aufrufs wird `V_BUSY` freigegeben, wenn dort der eigene Prozess steht.

## 4. Eingabe

### 4.1 Read

Rohmodus (`PD_RAW` gesetzt). Die Zeichen kommen vom Treiber (Read-Einsprung); vor jedem Lesen
wird der Seitenzeilenzähler des Ziels auf `PD_PAG` gesetzt. Ist das **erste** Zeichen das
Dateiende-Zeichen, ist das Ergebnis `QErr$EOF`. Jedes Zeichen wird mit `PD_EKO` als Echo
ausgegeben. Das Lesen endet nach `cD1` Zeichen oder nach dem Satzende-Zeichen (außer es ist
NUL). `cD1` liefert die Anzahl der gelesenen Zeichen.

### 4.2 ReadLn

Zeilenmodus. Die Zeile entsteht im Pfadpuffer, höchstens `min(cD1, 256)` Zeichen.

| Zeichen | Wirkung |
| --- | --- |
| NUL | ohne weitere Prüfung gespeichert |
| Rückschritt (`PD_BSP`) | letztes Zeichen entfernen; Echo `PD_BSE`, mit `PD_BSO` `PD_BSE` Leerzeichen `PD_BSE` |
| Zeile löschen (`PD_DEL`), Interrupt, Quit | Zeile leeren: mit `PD_DLO` durch Rückschritte, sonst Echo CR |
| Satzende (`PD_EOR`) | speichern, Echo, die Zeile mit diesem Zeichen an den Aufrufer kopieren; `cD1` = Länge |
| Dateiende (`PD_EOF`) | auf einer leeren Zeile `QErr$EOF`, sonst ein gewöhnliches Zeichen |
| Neu ausgeben (`PD_RPR`) | Echo CR und die Zeile erneut ausgeben |
| Wiederholen (`PD_DUP`) | den Rest der vorigen Zeile anhängen (bis zu ihrer größten Länge) |
| Pause (`PD_PSC`) | ignoriert |
| andere | mit `PD_UPC` in Großbuchstaben; gespeichert und als Echo ausgegeben; Steuerzeichen außer CR erscheinen als `.` |

Ist die Zeile voll, wird das Überlaufzeichen `PD_OVF` ausgegeben und das Zeichen verworfen.
Die Editierung verhält sich wie bei scf; Schritt 2 des Plans legt sie in Code, den beide
Manager gemeinsam nutzen.

### 4.3 Verzeichnis lesen

Jedes Read liefert den nächsten belegten Eintrag der Bitmaptabelle als 32-Byte-Verzeichniseintrag:

| Offset | Größe | Inhalt |
| --- | --- | --- |
| 0 | 28 | Bitmap-Name, im letzten Zeichen Bit 7 gesetzt, Rest 0 |
| 28 | 4 | Index in der Bitmaptabelle (die „Dateideskriptor-Adresse“ für `QSS_FDInf`) |

`cD1` liefert 32. Ist `cD1` kleiner als 32, werden nur so viele Byte kopiert. Nach der letzten
Bitmap: `QErr$EOF`.

## 5. Ausgabe

- **Write**: roh (`PD_RAW` gesetzt), jedes Byte unverändert.
- **WritLn**: mit `PD_UPC` werden Kleinbuchstaben zu Großbuchstaben; das Tabulatorzeichen
  `PD_Tab` wird zu Leerzeichen bis zum nächsten Vielfachen von `PD_Tabs` (ein Leerzeichen, wenn
  `PD_Tabs` = 0); die Ausgabe endet nach dem Satzende-Zeichen.
- **Zeilenende** (CR, bei Write und WritLn): Wurde eine Pause angefordert (`V_PAUS` des Ziels),
  wird die Eingabe bis zum Pausezeichen gelesen (die Tastatureingabe hat es gespeichert) und dann
  auf eine Taste gewartet. Mit `PD_PAU` zählt der Seitenzeilenzähler herunter; bei 0 wird auf eine
  Taste gewartet. In beiden Fällen werden Pausezeichen übersprungen, und die Taste, die das Warten
  beendet, wird verbraucht. Danach CR, Spalte 0 und im Zeilenmodus LF (mit `PD_ALF`) und `PD_NUL`
  Nullbytes.
- Jedes andere Zeichen zählt eine Spalte (`PD_Col`). Ein Echo von CR pausiert nicht.
- **Bitmap-Pfad**: Die Zeichen gehen an den Treiber (Write-Einsprung); `V_WAKE` des Ziels wird vor
  jedem Treiberaufruf gelöscht.
- **Konsolenpfad**: Die Zeichen gehen mit `Q$Write` über den Systempfad des Tastaturgeräts
  (8.2). Solange X-OFF gesetzt ist (6.2), schläft der Schreiber mit `V_WAKE` der Gerätestatik =
  sein Prozess; X-ON weckt ihn. Ohne Tastaturgerät wird die Ausgabe verworfen.
- `cD1` liefert die Anzahl der geschriebenen Zeichen; bei einem Fehler die bis dahin geschriebenen
  und den Fehler.

## 6. Datenlayouts

### 6.1 Pfaddeskriptor, Teil von q9wm

Die Felder ab `$2A` sind die von scf (Echogerät, Länge der vorigen Zeile, Rohmodus), die
Optionen ab `$80` wie bei scf. q9wm ergänzt:

| Offset | Größe | Inhalt |
| --- | --- | --- |
| `$44` | 2 | Bitmap-Index, -1 = keiner |
| `$46` | 4 | Bitmap-Block, 0 = keiner. **Der Grafiktreiber liest das Feld**, um die Bitmap eines Pfads zu finden |
| `$4A` | 2 | Verzeichnispfad: nächster Index |
| `$4C` | 2 | Attribute der Bitmap |
| `$4E` | 2 | Eigentümer |
| `$50` | 6 | Erstellungsdatum und -zeit: jj mm tt hh mm ss |
| `$56` | 4 | Größe der Bitmap in Byte |

### 6.2 Terminalteil (Gerätestatik und jeder Bitmap-Block)

| Offset | Größe | Inhalt | Geschrieben von |
| --- | --- | --- | --- |
| `$04` | 2 | `V_LPRC` Eigentümer; empfängt die Tastatursignale | q9wm |
| `$06` | 2 | `V_BUSY` belegender Prozess, 0 = frei | q9wm |
| `$08` | 2 | `V_WAKE` Prozess, der bei Eingabe geweckt wird | q9wm, Treiber |
| `$33` | 1 | `V_LINE` Zeilen bis zur Seitenpause | q9wm |
| `$34` | 1 | `V_PAUS` Pause angefordert | Tastatureingabe, q9wm |
| `$35`–`$37` | 3 | `V_INTR`, `V_QUIT`, `V_PCHR` | q9wm |
| `$39`, `$3A` | 2 | `V_XON`, `V_XOFF` | q9wm |
| `$54` | 2 | Zeichen im Eingabepuffer | Tastatureingabe, Treiber |
| `$56` | 4 | nächstes Zeichen aus dem Eingabepuffer | Treiber |
| `$5A` | 4 | nächster freier Platz im Eingabepuffer | Tastatureingabe |
| `$5E` | 256 | Eingabe-Ringpuffer | Tastatureingabe |
| `$15E` | 2 | Prozess, der bei Eingabe ein Signal bekommt (`QSS_SSig`), 0 = keiner | Treiber, Tastatureingabe |
| `$160` | 2 | sein Signalcode | Treiber |
| `$16A` | 1 | X-OFF empfangen (`$16A`–`$16B` wird als Wort geprüft) | Tastatureingabe |
| `$16C` | 2 | zweiter wartender Prozess; der Treiber setzt ihn, gelöscht zusammen mit `V_WAKE` | Treiber, Tastatureingabe |

Der Grafiktreiber liest den Eingabepuffer in seinem Read-Einsprung und schläft dort, bis Eingabe
kommt. Liest ein Aufrufer aus dem Aux-Puffer (6.4) oder meldet sich dort an, sperrt q9wm die
Interrupts des Geräts mit dem SR-Wert bei `$282` der Gerätestatik.

### 6.3 Gerätestatik, weitere Felder

| Offset | Größe | Inhalt |
| --- | --- | --- |
| `$176` | 4 | Tastaturleser: Deskriptor des Prozesses, der den Tastaturpfad übergeben hat (`QSS_KbdPath`), 0 = keiner |
| `$17A` | 84 | von q9wm nicht benutzt (frei gehalten) |
| `$1CE` | 2 | Systempfadnummer des Tastaturgeräts, -1 = keines |
| `$1D0` | 4 | von q9wm nicht benutzt (frei gehalten) |
| `$1D4` | 2 | Fokus-Umschaltzeichen (unteres Byte) |
| `$1EC` | 2 | Abschaltzähler der Anzeige; der Treiber zählt ihn herunter, 0 = Anzeige aus |
| `$1EE` | 2 | Abschaltzeit der Anzeige (Ladewert), 0 = nie |
| `$20E` | 4 | Bitmap-Block des Fensters mit dem Fokus; setzt der Treiber |
| `$212` | 1 | Fokusmodus: negativ = fest (Umschaltzeichen wirkungslos) |
| `$213` | 1 | Fokus an: ungleich 0 = Tasten gehen an `$20E`, 0 = Tasten gehen an die Konsole |
| `$214` | 4 | Offset des Funktionstasten-Zeigers im Bitmap-Block (`$198`), für den Tastaturtreiber |
| `$282` | 2 | SR-Wert, der die Interrupts des Geräts sperrt |
| `$38E` | 128 | Bitmaptabelle: 32 Zeiger auf Bitmap-Blöcke, 0 = frei |
| `$7F4C` | 4 | Standard-Funktionstastentabelle des Tastaturtreibers; der Grafiktreiber kopiert sie in jede neue Bitmap |
| `$7F50`–`$7FA7` | | Aux-Tastatur, 6.4 |

Der Treiber belegt diese Felder in seinem Init vor: Eingabepuffer leer, beide Zeiger auf `$5E`,
`$15E` = 0, X-OFF gelöscht, Tastaturpfad `$1CE` = -1, Fokus `$20E` = 0, Fokusmodus 0,
Bitmaptabelle leer, Aux-Zeiger auf `$7F5C`, Ende bei `$7F9C`, `$7FA4` = -1. Einen neuen
Bitmap-Block legt der Treiber mit demselben Terminalteil an.

### 6.4 Aux-Tastatur

| Offset | Größe | Inhalt |
| --- | --- | --- |
| `$7F50` | 4 | nächstes Zeichen heraus |
| `$7F54` | 4 | nächster freier Platz |
| `$7F58` | 4 | Ende des Puffers |
| `$7F5C` | 64 | Ringpuffer |
| `$7F9C` | 2 | Zeichen im Puffer |
| `$7F9E` | 2 | ungleich 0: Aux-Modus, alle Tasten gehen hierher |
| `$7FA0` | 2 | Prozess, der ein Signal bekommt, 0 = keiner |
| `$7FA2` | 2 | sein Signalcode |
| `$7FA4` | 2 | zurückgelegtes Zeichen, -1 = keines (q9wm verarbeitet es sofort, 7) |
| `$7FA6` | 2 | von q9wm nicht benutzt |

### 6.5 Bitmap-Block

Terminalteil wie in 6.2, danach:

| Offset | Größe | Inhalt |
| --- | --- | --- |
| `$198` | 4 | Funktionstastentabelle der Bitmap (`$600` Byte, vom Treiber) |
| `$19C` | | Bitmap-Deskriptor der Grafikschnittstelle |

Felder des Bitmap-Deskriptors, die q9wm benutzt (Offsets relativ zu ihm):

| Offset | Größe | Inhalt |
| --- | --- | --- |
| `$06` | 2 | Spalten (Pixel) |
| `$08` | 2 | Zeilen (Pixel) |
| `$0A` | 2 | Bits je Pixel |
| `$74` | 32 | Name, mit NUL abgeschlossen |
| `$98` | 2 | Attribute |
| `$9A` | 2 | Eigentümer |
| `$9C` | 6 | Erstellungsdatum und -zeit: jj mm tt hh mm ss |

### 6.6 Parameterblock von `QSS_CrBm`

| Offset | Größe | Inhalt |
| --- | --- | --- |
| 0 | 2 | Spalten |
| 2 | 2 | Zeilen |
| 4 | 2 | Bits je Pixel |
| 6 | 4 | Zeiger auf den Namen |

## 7. GetStat

| Code | Name | Verhalten |
| --- | --- | --- |
| `$00` | `QSS_Opt` | nichts (der I/O-Manager kopiert die Optionen) |
| `$0F` | `QSS_FD` | Dateideskriptor der Bitmap des Pfads (7.1) nach `cA0`, `cD2` Byte (≤ 0: nichts, > 256: `QErr$BMode`) |
| `$20` | `QSS_FDInf` | 16 Byte Dateideskriptor der Bitmap mit Index `cD3` nach `cA0`; freier Eintrag: `QErr$BmNotFound` |
| `$220` | `QSS_AuxKbd` | `cD2` ≠ 0: Aux-Modus an; löscht ein angemeldetes Aux-Signal |
| `$221` | `QSS_AuxRead` | nächstes Zeichen des Aux-Puffers nach `cD0`; ist er leer, schlafen, bis ein Zeichen kommt |
| `$222` | `QSS_AuxRdy` | `cD0` = wartende Zeichen; 0: `QErr$NotRdy` |
| `$223` | `QSS_AuxSSig` | Signal `cD2` senden, wenn Aux-Daten bereitstehen (sofort, wenn schon welche da sind); einmalig |
| `$224` | `QSS_AuxPut` | Zeichen `cD2` (unteres Byte) zurücklegen: q9wm verarbeitet es sofort im Kontext des Aufrufers wie eine Taste, ab Schritt 4 von Abschnitt 9 (Umschaltzeichen, Fokus, Sonderzeichen) |
| andere | | an den Treiber (GetStat-Einsprung) |

### 7.1 Dateideskriptor

16 Byte: Attribute (unteres Byte), Eigentümer (2), Datum jj mm tt hh mm (5), Linkzähler (1),
Größe (4), Erstellungsdatum jj mm tt (3). q9wm setzt den Linkzähler immer auf 1.

## 8. SetStat

Auf einem Bitmap-Pfad wird der aufrufende Prozess zuerst Eigentümer der Bitmap (`V_LPRC` des
Blocks).

| Code | Name | Verhalten |
| --- | --- | --- |
| `$00` | `QSS_Opt` | 28 Byte von `cA0` in die Optionen kopieren, die Sonderzeichen ins Ziel (wie in 3.5), dann an den Treiber; `QErr$UnkSvc` ist kein Fehler |
| `$100` | `QSS_CrBm` | Bitmap anlegen (8.1) |
| `$10A` | `QSS_SetKey` | Tastaturgerät abhängen; ein Gerätename ergibt `QErr$UnkSvc` (8.2) |
| `$226` | `QSS_KbdPath` | neu, nur q9wm: den Tastaturpfad des Aufrufers übernehmen (8.2) |
| `$227` | `QSS_KeyIn` | neu, nur q9wm: eine Taste vom Tastaturleser (Abschnitt 10) |
| andere | | an den Treiber (SetStat-Einsprung); dazu gehören die Fenster-, Font-, Zeichen- und Treibercodes `$101`–`$109`, `$10B`–`$13F`, ab `$140` |

### 8.1 `QSS_CrBm`

- `cA0` → Parameterblock (6.6), `cD2` = Attribute.
- Name länger als 28 Zeichen: `QErr$BNam`; eine Bitmap dieses Namens gibt es schon:
  `QErr$BmExists`.
- Der Treiber legt die Bitmap an (SetStat `$100`) und gibt ihren Block in `cA0` zurück; q9wm
  stellt danach das `cA0` des Aufrufers wieder her.
- Danach schreibt q9wm in den Deskriptor: Attribute = `cD2`, Eigentümer = unteres Byte der Gruppe
  und unteres Byte des Benutzers des Pfads, Erstellungsdatum und -zeit aus `Q$Time`
  (gregorianisch, Jahr modulo 100).

### 8.2 `QSS_SetKey` und `QSS_KbdPath`

q9wm öffnet in einem Manager-Aufruf kein Gerät: Ein geschachteltes `Q$Open` überläuft den
Systemstapel des aufrufenden Prozesses. Der Tastaturleser `q9kbd` (Abschnitt 10) öffnet das
Tastaturgerät im Benutzerzustand und übergibt seinen Pfad. q9wm benutzt das Gerät danach nur
über diesen Systempfad und öffentliche I/O-Aufrufe; seinen Treiber ruft es nicht direkt auf.

`QSS_SetKey`: Mit `cA0` = 0 das Tastaturgerät abhängen. Mit einem Gerätenamen in `cA0` (die
ältere Form) antwortet q9wm mit `QErr$UnkSvc`. Abhängen markiert es als abgehängt (`$1CE` =
-1), löscht den Leser (`$176`), schließt den Pfad von q9wm und schickt einem laufenden Leser
`QS$Abort`, außer er ist selbst der Aufrufer; der Leser endet.

`QSS_KbdPath`: `cA0` = Pfadnummer des Tastaturgeräts in der Pfadtabelle des Aufrufers, `cD2` =
Umschaltzeichen (unteres Byte), `cD3` = Fokusmodus (< 0 fest an, 0 aus, > 0 an); `$212`/`$213`
werden `$FFFF`, `$0000` oder `$00FF`.

1. Der Aufrufer hat das Gerät im Update-Modus geöffnet und seine Pfadoptionen gesetzt
   (`QSS_Opt`): Echo, Großschreibung, Auto-LF, Nullbytes, Seitenpause sowie Pause-, Interrupt-,
   Quit-, X-ON- und X-OFF-Zeichen sind 0. So kommt jede Taste unverändert an, und nur
   Abschnitt 9 wertet sie aus.
2. Pfadnummer 32 oder größer oder ein leerer Eintrag: `QErr$BPNum`. Ein Leser, der noch läuft
   und den Tastaturpfad noch hält (`Q$GProcP`, Pfadtabelle): `QErr$DevBsy`. Das Gerät eines
   beendeten Lesers wird vorher ohne Signal abgehängt.
3. q9wm nimmt die Systempfadnummer aus der Pfadtabelle (`P$Path`) und trägt sich mit `Q$Dup`
   im Systemzustand als weiterer Benutzer ein; so bleibt der Pfad für die Konsolenausgabe
   (Abschnitt 5) offen, wenn der Leser endet. Sie kommt nach `$1CE`, der Aufrufer nach `$176`.
4. Tastaturverknüpfung: SetStat 1234 auf dem Tastaturpfad, `D2` = Adresse von `$20E`. Kennt der
   Treiber sie, liefert er in `D0` seine Standard-Funktionstastentabelle: sie kommt nach
   `$7F4C`, `$198` nach `$214`. Ein Treiber ohne sie ist kein Fehler.

## 9. Tastatureingabe

Für jede Taste tut der Tastaturleser in dieser Reihenfolge:

1. (Ein mit `QSS_AuxPut` zurückgelegtes Zeichen beginnt bei Schritt 4, siehe Abschnitt 7.)
2. Anzeige: Ist der Abschaltzähler 0 (Anzeige aus) und die Abschaltzeit nicht 0, geht die
   Anzeige wieder an; im Fokusmodus (`$213` ≠ 0) wird diese Taste verworfen. In jedem Fall wird
   der Zähler mit der Abschaltzeit neu geladen.
3. Aux-Modus: Die Taste geht in den Aux-Puffer (verworfen, wenn er voll ist); ein angemeldeter
   Prozess bekommt einmal sein Signal.
4. Umschaltzeichen (nicht im festen Modus): schaltet `$213` um, die Taste wird verworfen.
5. Ziel: bei Fokus an der Bitmap-Block bei `$20E` (keiner: Taste verwerfen), sonst die
   Gerätestatik (Konsole).
6. Sonderzeichen des Ziels (6.2), außer die Taste ist NUL:
   - Interrupt / Quit: Signal `QS$Intrpt` / `QS$Abort` an `V_LPRC` des Ziels (falls gesetzt),
     dann die Taste speichern;
   - Pause: `V_PAUS` setzen, die Taste speichern;
   - X-ON: X-OFF löschen, `V_WAKE` wecken; nicht gespeichert;
   - X-OFF: X-OFF setzen; nicht gespeichert.
7. In den Eingabepuffer schreiben (verworfen, wenn 256 Zeichen warten). Ein mit `QSS_SSig`
   angemeldeter Prozess bekommt einmal sein Signal; der Prozess in `V_WAKE` bekommt `QS$Wake`,
   und `V_WAKE` und `$16C` werden gelöscht.

Wegen der Pfadoptionen aus 8.2 reicht der Treiber des Tastaturgeräts jedes Zeichen weiter.

## 10. Tastaturleser

Irgendein Prozess muss auf Tasten warten und Abschnitt 9 ausführen, auch wenn gerade kein
Programm liest. Ein Manager darf so einen Prozess nicht von Hand bauen (Deskriptor von
`Q$AllPrc`, eigener Registerrahmen, dann `Q$AProc`): Rahmen und Deskriptorfelder sind Interna
des Kernels. Im Q9-Kernel enthält der gesicherte Rahmen d0–d7/a0–a6 (60 Byte), danach SR und
PC; `Q$AProc` erwartet Stapel und Rahmen von `Q$Fork`, und der Deskriptorbereich ab `$2C0`
gehört dem Debugger.

Entscheidung: Das kleine Programm **`q9kbd`** liest die Tastatur im Benutzerzustand und gibt die
Tasten an q9wm weiter.

1. `q9kbd` öffnet den Konsolenpfad `/<dev>` und das Tastaturgerät, setzt die Pfadoptionen aus
   8.2 und übergibt den Tastaturpfad mit `QSS_KbdPath` (Argumente: Pfadnummer, Umschaltzeichen,
   Fokusmodus).
2. Es liest nur, wenn `QSS_Ready` eine wartende Taste meldet; sonst lässt es sich mit
   `QSS_SSig` ein Signal geben und schläft (höchstens eine Viertelsekunde, falls ein Signal
   verloren geht). Ein wartendes `Q$Read` würde das Gerät belegen und die Ausgabe aller
   anderen Prozesse darauf aufhalten.
3. Jede Taste geht mit SetStat `QSS_KeyIn` auf dem Konsolenpfad an q9wm (`cD2` = Taste); q9wm
   führt Abschnitt 9 im Kontext von `q9kbd` aus und braucht dafür keinen geschachtelten
   I/O-Aufruf.
4. Es gibt nur einen Leser (8.2). `QSS_KeyIn` von einem anderen Prozess oder nach dem Abhängen
   liefert `QErr$EOF`; `q9kbd` endet dann. `QSS_SetKey` 0 schickt ihm `QS$Abort`.
5. Die Startdatei startet `q9kbd` im Hintergrund. Seine Optionen legt seine eigene
   Handbuchseite fest.

Das braucht nur öffentliche Dienste und läuft auf 68k, x86 und ESP32 gleich. Erwogen wurden
außerdem: der lesende Prozess holt die Tasten selbst (Interrupt und Quit kämen nicht an, solange
ein Programm nur schreibt), der Tastaturtreiber liefert die Tasten an q9wm (neue
Treiberschnittstelle; später mit dem Compositor möglich), ein neuer Kerneldienst für
Systemprozesse (Kerneländerung) und q9wm, das das Gerät in `QSS_SetKey`/`QSS_KbdRun` selbst
öffnet und liest (die erste Fassung: das geschachtelte `Q$Open` überlief den Systemstapel des
Aufrufers).

## 11. Treiberschnittstelle

Einsprung wie bei scf: Treibermodul + Wort bei (Treibermodul + `QM$Exec` + Platz), Platz 2 Read,
4 Write, 6 GetStat, 8 SetStat. Register: `D0` Zeichen oder Statuscode, `A1` Pfaddeskriptor, `A2`
die **Gerätestatik** (auch bei einem Bitmap-Pfad; der Treiber findet die Bitmap über `$46` des
Pfaddeskriptors), `A4`–`A6` wie am Manager-Einsprung. Statuscodes gehen in `D0` und in `cD1` des
Aufrufers an den Treiber; ruft q9wm den Treiber mit einem eigenen Code auf (`QSS_Open`, `QSS_Close`,
`QSS_Relea`), sichert es `cD1` vorher und stellt es danach wieder her.

Alle Zugriffe auf die Gerätestatik (6.2–6.4) liegen in einem C-Modul von q9wm. So kann das
Layout später durch eine neue Treiberschnittstelle ersetzt werden (README, „Kompatibilität“).

## 12. Fehlercodes

| Code | Name | Bedeutung |
| --- | --- | --- |
| `$4100` | `QErr$BmExists` | eine Bitmap dieses Namens gibt es schon |
| `$4101` | `QErr$BmBusy` | Bitmap ist belegt |
| `$4102` | `QErr$BmNotFound` | Bitmap nicht gefunden |

Daneben: `QErr$BMode`, `QErr$BPNam`, `QErr$BNam`, `QErr$DevBsy`, `QErr$EOF`, `QErr$NotRdy`, `QErr$UnkSvc` und
die Fehler des Treibers (`$4000`–`$4012`).

## 13. Entscheidungen, wo die Schnittstelle Spielraum lässt

- Der Linkzähler im Dateideskriptor ist immer 1 (7.1).
- Ein Verzeichnis-Read kopiert höchstens `cD1` Byte (4.3).
- Tastaturleser `q9kbd` im Benutzerzustand mit `QSS_KbdPath` und `QSS_KeyIn` (8.2, Abschnitt 10);
  q9wm öffnet selbst kein Gerät.

## 14. Tests für Schritt 1

Testtreiber mit Bitmaps im RAM (ohne Anzeige): legt bei `QSS_CrBm` Bitmap-Blöcke an, führt die
Bitmaptabelle, bedient seinen Read-Einsprung aus dem Eingabepuffer und protokolliert seinen
Write-Einsprung. Im Emulator:

1. `QSS_CrBm` zweimal mit demselben Namen (`QErr$BmExists`), Namen mit 28 und 29 Zeichen.
2. `/<dev>/<bitmap>` in beliebiger Schreibweise öffnen, unbekannter Name, Name mit einem weiteren
   Element dahinter.
3. Verzeichnis auflisten; `QSS_FD`, `QSS_FDInf` mit belegtem und freiem Index.
4. Write/WritLn mit Tabulatoren, Großschreibung, Seitenpause; Read/ReadLn mit jedem
   Editierzeichen.
5. Tastatur: `q9kbd` mit einem Terminal als Tastaturgerät starten, Fokus umschalten, Interrupt
   an den Eigentümer, X-ON/X-OFF auf dem Konsolenpfad, Aux-Modus mit allen fünf Codes;
   `QSS_SetKey` mit Namen (`QErr$UnkSvc`), ein zweites `QSS_KbdPath` (`QErr$DevBsy`), Abhängen,
   während `q9kbd` läuft.
6. Zwei Prozesse auf derselben Bitmap (Belegen, `Q$IOQu`), Close mit geerbten Pfaden.
