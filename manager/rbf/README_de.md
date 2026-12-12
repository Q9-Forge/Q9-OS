# rbf – Dateimanager für Datenträger

Englische Fassung: [README.md](README.md)

`rbf` verwaltet Dateien und Verzeichnisse auf Blockgeräten: Öffnen, Anlegen, Lesen, Schreiben,
Positionieren, Löschen, Verzeichnisse (`Q$MakDir`, `Q$ChgDir`), Belegungskarte, Satzsperren,
Einzelbenutzerdateien und die Pfadoptionen, die Programme mit `SS_Opt` lesen. Treiberschnittstelle
und Datenträgeraufbau stehen in [docs/abi_de.md](docs/abi_de.md).

| Datei | Inhalt |
|---|---|
| `rbf_32/q9rbf.c` | gemeinsamer 32-Bit-Dateimanager für x86 und ESP32 |
| `rbf_x86/`, `rbf_esp32/` | plattformspezifische Moduleinstiege und Treiberaufrufe |
| `rbf_68k/q9rbf.c` | der 68k-Dateimanager in C |
| `rbf_68k/q9rbf_68k_entry.a` | Modulkopf, Einsprungtabelle, Treiber- und Kernel-Adapter |
| `build.sh` | Bau mit der QCC-Kette (Modul `build/rbf`, Besitzer 0.0) |

Test: `manager/tests/run_io_chain_test.sh` (Emulator, zusammen mit scf und den Treibern).

Der 32-Bit-Manager erkennt außerdem OS-9000-RBF mit 512-Byte-Blöcken: Er liest, legt Dateien und Verzeichnisse an, schreibt, benennt um und löscht dort (SetStat: SS_Size und SS_Rename). Verzeichniseinträge behalten ihr natives 64-Byte-Format; Q9-Tools `dir` unterstützt beide Formate. Der 68k-Manager bleibt unverändert. Details und Hosttests: [common/README.md](common/README.md).
