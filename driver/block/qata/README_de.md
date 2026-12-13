# qata – ATA/CF-Treiber für RBF

Treiber für ATA-Platten und CompactFlash im True-IDE-Modus (PIO, Polling),
in C für QCC (`modul driver`), Modulname `qata`. Grundlage sind die
öffentlichen ATA/ATAPI- und CF+-Spezifikationen.

English version: [README.md](README.md)

## Funktionen

- Datenbus 8 oder 16 Bit, Byte-Reihenfolge der Datenwörter umschaltbar
- Registerabstand (Stride) einstellbar, weil Boards die ATA-Register
  unterschiedlich verdrahten
- Master/Slave
- MBR-Partition 1..4, oder die ganze Platte (Partition 0 oder kein
  gültiger MBR; Größe aus IDENTIFY, LBA28)
- Grenzprüfung gegen die Partitionsgröße; Start = Partitionsstart +
  LSN-Offset aus dem Deskriptor
- Logische Sektorgröße aus `PD_SSize` des Deskriptors (`SS_VarSect`): 512 direkt, 256 durch Deblocking
  (Lesen/Ändern/Schreiben)
- PIO-Mode per SET FEATURES (Deskriptor, 0 = nicht setzen)
- Nach dem Lesen von LSN 0 werden die ersten 21 Bytes in die
  Laufwerkstabelle kopiert
- GetStat `Size`, SetStat `Reset`; andere Codes liefern `QErr$UnkSvc`

Fehler: `QErr$Unit`, `QErr$Sect`, `QErr$Read`, `QErr$Write`,
`QErr$NotRdy`, `QErr$BTyp`, `QErr$UnkSvc`.

## Gerätedeskriptor

Das DevCon-Feld (16 Bit bei Offset `0x3C`, relativ zum Deskriptor) zeigt
auf diese Konstanten:

| Offset | Größe | Feld |
|---|---|---|
| 0 | 1 | bus16 (0 = 8 Bit, 1 = 16 Bit) |
| 1 | 1 | stride (Abstand der ATA-Register in Bytes, 0 gilt als 1) |
| 2 | 1 | drive (0 = Master, 1 = Slave) |
| 3 | 1 | partition (0 = ganze Platte, 1..4) |
| 4 | 1 | flags (2 = Datenwort tauschen; 1 = Interrupt und 4 = Mehrsektor sind vorgesehen, aber nicht umgesetzt) |
| 5 | 1 | pio_mode (0 = nicht setzen, 1..5 = PIO-Mode 0..4) |
| 8 | 4 | lsn_offset (wird zum Partitionsstart addiert) |

Deskriptormodule erzeugt `tools/mkdesc.py` ohne Assembler, z. B.
für einen Slave:

```sh
python3 tools/mkdesc.py q1 qata port=0xFFFFE000 drv=1 devcon=000101000000000000000000 -o q1
```

Statischer Speicher: 576 Byte, die ersten 16 Byte gehören dem
Dateimanager.

## Bauen und testen

```sh
export Q9SDK=/pfad/zum/Q9SDK
qmake             # build/qata und der Board-Deskriptor build/q0 (build.sh)
qmake test        # Hosttest (tests/run_tests.sh)
qmake clean
```

`qmake` geht auch von der Repo-Wurzel oder von `driver/` aus; dann werden
alle eingetragenen Treiber gebaut. Ohne qmake: `sh build.sh` und
`sh tests/run_tests.sh`.

Der Test baut den Treiber, den 68000-Emulator Musashi, das Testprogramm
und den Deskriptor `tests/build/qtest_desc` und lässt den Treiber gegen ein
nachgebildetes ATA-Gerät laufen (`tests/qata_test.c`): sechs
Konfigurationen, Platte ohne MBR, PIO-Mode und das echte Deskriptormodul,
zusammen 90 Prüfungen.

## Offen

- Interruptbetrieb und READ/WRITE MULTIPLE (nur als Flag vorgesehen)
- Lauf im Q9-Flux-Boot und am Board
- Rückgabe von `Size` und der Code `DevNm` gegen das RBF-Verhalten prüfen
- Zeitüberschreitung über eine Zählschleife, nicht über die Uhr
