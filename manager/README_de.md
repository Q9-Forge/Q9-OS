# manager

Englische Fassung: [README.md](README.md)

Dateimanager des Q9-Systems, je Manager ein Ordner. CPU-Teile folgen dem Muster der anderen
Bauteile (`<name>_68k/`, später `<name>_common/` für gemeinsame Teile).

| Ordner | Modul | Stand |
|---|---|---|
| [`pipe/`](pipe/README_de.md) | `pipeman` | 68k, in C; Emulatortest grün |
| [`rbf/`](rbf/README_de.md) | `rbf` | 68k, in C; Dateien auf Datenträgern |
| [`scf/`](scf/README_de.md) | `scf` | 68k, in C; Terminals |
| [`tests/`](tests/run_io_chain_test.sh) | | Emulatortest von rbf, scf und den SCF-Treibern |

Der Null-Treiber für Pipes und `/nil` liegt in [`../driver/scf/null`](../driver/scf/null/README_de.md).
