# driver

Gerätetreiber des Q9-Systems, ein Ordner je Dateimanager (`rbf/`, `scf/`,
…) und darunter ein Ordner je Treiber.

English version: [README.md](README.md)

| Ordner | Treiber |
|---|---|
| `rbf/` | `qata` – ATA/CompactFlash |
| `scf/` | `sc68681` (68681-DUART, Konsole), `null` (Pipes, /nil) |

## Einen Treiber hinzufügen

1. `driver/<dateimanager>/<treiber>/` mit den Quellen und einer
   `q9makefile` mit den Zielen `all`, `test` und `clean` anlegen (Vorlage:
   `rbf/qata/q9makefile`).
2. Den Ordnernamen in `driver/<dateimanager>/q9makefile` bei `SUBDIRS`
   eintragen.
3. Ein neuer Dateimanager-Ordner kommt in `driver/q9makefile` zu
   `SUBDIRS`.

`qmake` in `driver/` baut dann alle Treiber, `qmake test` lässt alle
Treibertests laufen.
