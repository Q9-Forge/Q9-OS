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

Test: `manager/tests/run_io_chain_test.sh` (Emulator, zusammen mit scf und den Treibern).

Der 32-Bit-Manager erkennt außerdem OS-9000-RBF in beiden Byte-Reihenfolgen mit 512-Byte-Blöcken: Er liest, legt Dateien und Verzeichnisse an, schreibt, benennt um und löscht dort (SetStat: SS_Size und SS_Rename). Verzeichniseinträge behalten ihr natives 64-Byte-Format; Q9-Tools `dir` unterstützt beide Formate. Der 68k-Manager weist OS-9000-Datenträger mit Fehler 249 (falscher Typ) ab. Details und Hosttests: [common/README.md](common/README.md).
