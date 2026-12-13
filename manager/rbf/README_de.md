# rbf – Dateimanager für Datenträger

Englische Fassung: [README.md](README.md)

`rbf` verwaltet Dateien und Verzeichnisse auf Blockgeräten: Öffnen, Anlegen, Lesen, Schreiben,
Positionieren, Löschen, Verzeichnisse (`Q$MakDir`, `Q$ChgDir`), Belegungskarte, Satzsperren,
Einzelbenutzerdateien und die Pfadoptionen, die Programme mit `SS_Opt` lesen. Treiberschnittstelle
und Datenträgeraufbau stehen in [docs/abi_de.md](docs/abi_de.md).

| Datei | Inhalt |
|---|---|
| `rbf_common/q9rbf.c` | gemeinsamer 32-Bit-Dateimanager für x86 und ESP32 |
| `tools/image/x86/build_manager.sh`, `rbf_esp32/` | plattformspezifische Moduleinstiege und Treiberaufrufe |
| `rbf_68k/q9rbf.c` | der 68k-Dateimanager in C |
| `rbf_68k/q9rbf_68k_entry.a` | Modulkopf, Einsprungtabelle, Treiber- und Kernel-Adapter |
| `build.sh` | Bau mit der QCC-Kette (Modul `build/rbf`, Besitzer 0.0) |

Test: `manager/tests/run_io_chain_test.sh` (Emulator, zusammen mit scf und den Treibern).
