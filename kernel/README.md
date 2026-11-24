# Q9-Kernel

Kernel des Q9-Systems für mehrere CPUs, mit möglichst viel gemeinsamem
C-Code.

| Ordner | Inhalt | Stand |
|---|---|---|
| `kernel_x86/` | Q9-Kernel für 32-Bit-x86 | vorhanden, siehe [`kernel_x86/README.md`](kernel_x86/README.md) |
| `kernel_68k/` | Q9-Kernel für 68k | folgt |
| `kernel_common/` | gemeinsamer, CPU-unabhängiger Teil | folgt |
| `ioman/` | I/O-Manager (Modul `ioman`) | Prototyp, siehe [`ioman/README.md`](ioman/README.md) |
| `driver/` | Gerätetreiber, nach Dateimanager geordnet | `rbf/qata` (ATA/CF), siehe [`driver/rbf/qata/README.md`](driver/rbf/qata/README.md) |
| `tools/` | Hilfsprogramme | `mkdesc.py` (Gerätedeskriptoren) |

Das alte Verzeichnis `Q9-KERNEL/` wird gelöscht, wenn alles hierher
umgezogen ist.

## Regeln

- Der Code ist eigenständig geschrieben. Er stimmt mit keinem fremden
  Kernel überein und wird aus keinem übernommen.
- Kommentare und Dokumentation sprechen vom Q9-System. Namen von Diensten
  und Fehlern: `Q$Name` / `QErr$Name` im Text, `Q9_SVC_…`, `Q9_IO_…`,
  `Q9_ERR_…` im Code; die Nummern legt die Q9-Schnittstelle fest, damit
  bestehende Programme laufen.
- Gemeinsamer Code kommt nach `kernel_common/`; CPU-Abhängiges in die
  CPU-Verzeichnisse, im gemeinsamen Code nur sparsam mit `#ifdef`.
