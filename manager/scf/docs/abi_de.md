# SCF: Schnittstelle zu Treiber und I/O-Manager

Englische Fassung: [abi.md](abi.md)

Grundlage für `scf_68k/q9scf.c` und `scf_68k/q9scf_68k_entry.a`. Die Offsets gehören zur
Q9-Schnittstelle und bleiben binärkompatibel.

## Treiberaufruf

Einsprung: Treibermodul + Wort[Treibermodul + `M_EXEC` + Slot] (Slot 2 Read, 4 Write,
6 GetStat, 8 SetStat). Register: `D0` Zeichen bzw. Statuscode, `A1` Pfaddeskriptor, `A2`
statischer Speicher, `A4` Prozess, `A5` Registerabbild des Aufrufers, `A6` Systemglobale. Read
liefert das Zeichen in `D0.b`; Fehler über Carry und `D1.w`. Vor jedem Aufruf wird `V_WAKE`
gelöscht. Read blockiert im Treiber.

## Statischer Speicher (SCF-Teil)

| Offset | Feld | Bedeutung |
|---|---|---|
| 4 | V_LPRC | letzter Prozess; Ziel der Tastatursignale |
| 6 | V_BUSY | Prozess, der das Gerät gerade benutzt (0 = frei) |
| 8 | V_WAKE | vom Treiber zu weckender Prozess |
| 10 | V_PATHS | Liste der offenen Pfade |
| 46 | V_DEV2 | statischer Speicher des Echo-Geräts |
| 50 | V_TYPE | Parität und Format aus `PD_PAR` |
| 51 | V_LINE | Zeilen bis zur Seitenpause |
| 52 | V_PAUS | Treiber hat das Pausezeichen gesehen |
| 53/54/55 | V_INTR, V_QUIT, V_PCHR | Unterbrechungs-, Abbruch-, Pausezeichen |
| 57/58 | V_XON, V_XOFF | Flusskontrolle |
| 70 | V_HANGUP | Leitung verloren; alle Pfade liefern dann `QErr$HangUp` |

SCF schreibt die Zeichen beim Belegen des Geräts aus den Pfadoptionen hierher.

## Pfaddeskriptor (SCF-Teil)

`PD_DV2` (42): Gerätetabelleneintrag des Echo-Geräts, per `Q$Attach` auf den Namen bei
Deskriptor + `PD_D2P` geholt. **Alle Ausgabe läuft über dieses Gerät**; ohne Echo-Gerät gibt
es keine Ausgabe. `PD_BUF` (14): Zeilenpuffer mit 256 Bytes. Eigene Felder: 46 Länge der
vorigen Zeile, 48 Rohmodus, 50 Leitung verloren.

Optionen ab 128: UPC 1, BSO 2, DLO 3, EKO 4, ALF 5, NUL 6, PAU 7, PAG 8, BSP 9, DEL 10, EOR 11,
EOF 12, RPR 13, DUP 14, PSC 15, INT 16, QUT 17, BSE 18, OVF 19, PAR/BAU 20 (Wort), D2P 22
(Wort), XON 24, XOFF 25, TAB 26, TABS 27, TBL 28 (Gerätetabelleneintrag); Spalte bei 32
(Wort). `SS_Opt` schreiben übernimmt die ersten 28 Bytes.

## Abläufe

- **Open:** nur ein Gerätename ist erlaubt (`Q$PrsNam`), kein Verzeichnismodus; Puffer
  anlegen; Echo-Gerät anhängen; Leitungseinstellung vom nächsten Pfad des Geräts übernehmen;
  Treiber-SetStat 42 (unbekannt = in Ordnung).
- **Close:** wird bei jedem Close gerufen. Hält der Prozess den Pfad nicht mehr: SetStat 27,
  `V_LPRC` an den Elternprozess weitergeben, falls der den Pfad noch hat. Bei `PD_COUNT` 0:
  SetStat 43, Echo-Gerät lösen, Puffer freigeben.
- **Gerät belegen:** vor Read, Write und SetStat `V_BUSY` beider Geräte auf den eigenen
  Prozess setzen; ist eines belegt, alles freigeben und per `Q$IOQu` auf den Besitzer warten.
  Ein Signal unter 32 beendet das Warten.
- **Zeilenende bei Ausgabe:** CR beachtet eine Pause (`V_PAUS`) und die Seitenpause, setzt die
  Spalte zurück und hängt im formatierten Modus LF (`PD_ALF`) und `PD_NUL` Nullen an.

## Hinweise zum Compiler (QCC)

- Geklammerte Zuweisungsziele (`(*p) = 0`) werden abgelehnt; `*p = 0` geht.
- `extern`-Prototypen wählen eine andere Aufrufkonvention mit einem nicht reentranten
  Zwischenspeicher im Code; Prototypen ohne `extern` nutzen die eigene Stack-Konvention.
- Die Fehlermeldung des Frontends ist nur `FAIL`, ohne Zeile.
- Modulgröße: 12,7 KB in C gegenüber 2,3 KB der früheren Assembler-Fassung.
