# rbf – Dateimanager für Datenträger

Englische Fassung: [README.md](README.md)

Zwei Dateimanager, beide mit dem Modulnamen `rbf`, damit jeder Gerätedeskriptor `rbf` nennt: der
68k-Dateimanager (klassisches OS-9-RBF, Datei `rbf`) und der Dateimanager der 32-Bit-Ports mit
32-Bit-Zeigern (x86, ESP32; später RV32), der klassisches und OS-9000-RBF kann (Datei `rbf32`).

`rbf` verwaltet Dateien und Verzeichnisse auf Blockgeräten: Öffnen, Anlegen, Lesen, Schreiben,
Positionieren, Löschen, Verzeichnisse (`Q$MakDir`, `Q$ChgDir`), Belegungskarte, Satzsperren,
Einzelbenutzerdateien und die Pfadoptionen, die Programme mit `SS_Opt` lesen. Treiberschnittstelle
und Datenträgeraufbau stehen in [docs/abi_de.md](docs/abi_de.md).

| Datei | Inhalt |
|---|---|
| `rbf_common/volume.h` | klassisches Datenträgerformat, Belegung je Cluster, Segmente, Verzeichniseinträge und Pfadlauf über Sektor-Lese- und Schreibaufrufe |
| `rbf_common/q9rbf.c` | Datei `rbf32` (Modul `rbf`): gemeinsamer 32-Bit-Dateimanager für x86 und ESP32 |
| `tools/image/x86/build_manager.sh`, `rbf_esp32/` | plattformspezifische Moduleinstiege und Treiberaufrufe |
| `rbf_68k/q9rbf.c` | Modul `rbf`: der 68k-Dateimanager in C |
| `rbf_68k/q9rbf_68k_entry.a` | Modulkopf, Einsprungtabelle, Treiber- und Kernel-Adapter |
| `build.sh` | Bau des 68k-Moduls mit der QCC-Kette (`build/rbf`, Besitzer 0.0); `rbf32`: `tools/image/x86/build_manager.sh rbf` (x86-Image), `kernel/ports/esp32/modules.py` (ESP32) |

## Nativer Manager (ARM64, Pi 400)

`rbf_native/rbffm.c` baut das Modul `rbf` für die 64-Bit-Ports. Er bindet den gemeinsamen
Plattencode aus `rbf_common/q9rbf.c` ein (klassisches und OS-9000-RBF) und setzt die native
Blockmanager-Schnittstelle von `fatfm` um: eine Instanz je Laufwerk, Sektorzugriffe über den
gemeinsamen Blocktreiber, eine primäre MBR-Partition oder das ganze Gerät. Auf dem Pi 400 nennt die
Beschreibung `/c0` (`kernel/ports/arm64/pi400/native/c0.json`) die SD-Partition 2;
`packaging/release.py --rbf-size` legt sie unformatiert an, und Q9-Tools `format /c0` erzeugt das
Dateisystem. `/c0@` öffnet die Partition roh für `format`; rohes Schreiben in eine FAT-Partition wird
abgewiesen. `/dd` ist am Pi 400 `/c0`, wenn dort ein vollständiges System liegt (`startup`,
`CMDS/q9sh` und `SYS/q9ready` mit dem Text `Q9ROOT1`), sonst die FAT-Partition `/sd0`. `q9boot` und
`q9pi400.img` bleiben immer auf `/sd0`, denn Firmware und Startlader lesen nur FAT; `ddsync` und
`scp` aktualisieren sie dort. Die OS-9000-Zeitstempel
kommen von der Systemuhr und bleiben 0, solange sie nicht gestellt ist.
Host-Test: `python3 kernel/ports/arm64/tests/rbf/manager_test.py` (braucht das Q9-Tools-Werkzeug `rbf`).

Test: `manager/tests/run_io_chain_test.sh` (Emulator, zusammen mit scf und den Treibern).

Der 32-Bit-Manager erkennt außerdem OS-9000-RBF in beiden Byte-Reihenfolgen mit 512-Byte-Blöcken: Er liest, legt Dateien und Verzeichnisse an, schreibt, benennt um und löscht dort (SetStat: SS_Size und SS_Rename). Verzeichniseinträge behalten ihr natives 64-Byte-Format; Q9-Tools `dir` unterstützt beide Formate. Der 68k-Manager weist OS-9000-Datenträger mit Fehler 249 (falscher Typ) ab. Details und Hosttests: [common/README.md](common/README.md).
