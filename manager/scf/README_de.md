# scf – Dateimanager für Terminals

Englische Fassung: [README.md](README.md)

`scf` bedient zeichenorientierte Geräte (Terminals): Zeileneditor für `Q$ReadLn` (Rückschritt,
Zeile löschen, Echo, Pause, Großschreibung), `Q$WritLn` mit Zeilenvorschub, die Optionstabelle
(`SS_Opt`), Signale für Unterbrechungs- und Abbruchtaste und je Gerät nur einen Benutzer
gleichzeitig. Schnittstelle: [docs/abi_de.md](docs/abi_de.md).

| Datei | Inhalt |
|---|---|
| `scf_common/q9scf.c` | gemeinsamer 32-Bit-Dateimanager für x86 und ESP32 |
| `tools/image/x86/build_manager.sh` und `scf_esp32/` | plattformspezifische Einstiegstabellen und Kernel-Aufrufe |
| `scf_68k/q9scf.c` | der 68k-Dateimanager in C |
| `scf_68k/q9scf_68k_entry.a` | Modulkopf, Einsprungtabelle, Treiber- und Kernel-Adapter |
| `build.sh` | Bau mit der QCC-Kette (Modul `build/scf`, Besitzer 0.0) |

Test: `manager/tests/run_io_chain_test.sh`.
