# RBF: Schnittstelle zu Treiber, I/O-Manager und Datenträger

Englische Fassung: [abi.md](abi.md)

Grundlage für `rbf_68k/q9rbf.c` und `rbf_68k/q9rbf_68k_entry.a`. Ergänzt die Dokumente des
I/O-Managers in `ioman/docs/`.

## Treiberaufruf

Einsprung: `V_DRIV + Wort[V_DRIV + M_EXEC + Slot]` (Slot 0 Init, 2 Read, 4 Write, 6 GetStat,
8 SetStat, 10 Term).

| Register | Read/Write | GetStat/SetStat |
|---|---|---|
| `D0` | Sektorzahl (RBF: immer 1) | Statuscode |
| `D2` | LSN | – |
| `A1` | Pfaddeskriptor | Pfaddeskriptor |
| `A2` | statischer Speicher | statischer Speicher |
| `A4`, `A5`, `A6` | Prozess, Registerabbild des Aufrufers, Systemglobale | ebenso |

Daten gehen über `PD_BUF`, Fehler über Carry und `D1.w`. Das Gerät wird um jeden Aufruf über
`V_BUSY` (statischer Speicher +6) belegt; ein belegtes Gerät reiht den Aufrufer mit `Q$IOQu`
ein.

## Pfaddeskriptor: Felder, die der Treiber liest

| Offset | Feld | Bedeutung |
|---|---|---|
| `$0E` | `PD_BUF` | Sektorpuffer |
| `$48` | `PD_DTB` | Laufwerkstabelle = statischer Speicher + `$36` + Laufwerk · 84 |
| `$81` | `PD_DRV` | Laufwerksnummer |
| `$94` | `PD_SSIZE` | Wort: Sektorgröße; der Treiber setzt sie bei GetStat `SS_VARSECT` (68) |
| `$96` | `PD_CNTL` | Wort: Steuerbits (Bit 0 des niedrigen Bytes: Formatieren gesperrt) |

`SS_DSIZE` (64) liefert die Größe des Mediums. Ohne `SS_VARSECT` gilt 256.

## Pfaddeskriptor: Arbeitsbereich des RBF

| Offset | Feld | Inhalt |
|---|---|---|
| 42 | `PD_SMF` | Bit 0: Rohzugriff (`/dev@`) |
| 46 | `PD_FDBUF` | zweiter Sektorpuffer mit dem Dateideskriptor |
| 50 | `PD_CP` | Byteposition |
| 54 | `PD_SIZ` | Dateigröße |
| 72 | `PD_DTB` | s. o. |
| 76 | `PD_BLSN` | LSN im Datenpuffer (`$FFFFFFFF` = keiner) |
| 80 | `PD_SHIFT` | Byte: log2 der Sektorgröße |
| 82 | `PD_BUFSZ` | Wort: Größe beider Puffer |
| 84–92 | `PD_MAPLSN`, `PD_MAPSZ`, `PD_CLUS`, `PD_TOT` | Belegungskarte, Clustergröße, Sektoren |
| 96, 100 | `PD_LKBEG`, `PD_LKEND` | gesperrter Bytebereich dieses Pfades |
| 104, 108 | `PD_FD`, `PD_DFD` | LSN des Dateideskriptors und des Verzeichnis-Deskriptors |

Optionsfelder, die Programme über `SS_OPT` sehen: `PD_ATT` 181, `PD_OFD` 182 (Byteadresse des
Dateideskriptors = LSN · Sektorgröße), `PD_ODFD` 186 (ebenso für das Elternverzeichnis),
`PD_DCP` 190 (Position des Eintrags darin; bei `.` 32), `PD_DVT` 194
(Gerätetabelleneintrag), `PD_SCTSIZ` 200 (Langwort, Sektorgröße), `PD_NAME` 224 (letzte
Pfadkomponente). getwd-Umsetzungen wie die der bash lesen diese Felder.

## Prozessdeskriptor

Arbeitsverzeichnis: Gerät bei `$148`, LSN des Verzeichnis-Deskriptors bei `$14E`.
Ausführungsverzeichnis: `$158` und `$15E`. Den Geräteeintrag setzt der I/O-Manager, die LSN
setzt RBF bei `Q$ChgDir`.

## Datenträger

Identifikationssektor (LSN 0): `DD_TOT` 0 (3 Byte), `DD_MAP` 4, `DD_BIT` 6, `DD_DIR` 8
(3 Byte, Wurzelverzeichnis), `DD_MAPLSN` 100, `DD_LSNSIZE` 104. Dateideskriptor: `FD_ATT` 0,
`FD_OWN` 1, `FD_DAT` 3, `FD_LNK` 8, `FD_SIZ` 9, `FD_CREAT` 13, Segmentliste ab 16 (je 3 Byte
LSN + 2 Byte Sektorzahl, Ende bei Zahl 0). Verzeichniseintrag 32 Byte: Name 28 Byte (letztes
Zeichen mit Bit 7), LSN des Deskriptors als Langwort ab 28.

## Annahmen

- Eigentümervergleich: `FD_OWN` hohes Byte = Gruppe, niedriges = Benutzer, verglichen mit den
  niedrigen Bytes von Gruppe und Benutzer des Prozesses. Gruppe 0 darf alles.
- Größe der Laufwerkstabelle 84 Byte (Wert der früheren Assembler-Fassung; mit einem Laufwerk
  unerheblich).
