# Q9-Kernel

Englische Fassung: [README.md](README.md)

Kernel des Q9-Systems für mehrere CPUs, mit möglichst viel gemeinsamem C-Code.

| Ordner | Inhalt | Stand |
|---|---|---|
| `kernel_x86/` | Q9-Kernel für 32-Bit-x86 | vorhanden, siehe [`kernel_x86/README_de.md`](kernel_x86/README_de.md) |
| `kernel_68k/` | Q9-Kernel für 68k | vorhanden, siehe [`kernel_68k/README_de.md`](kernel_68k/README_de.md) |
| `kernel_common/` | gemeinsamer, CPU-unabhängiger Teil | folgt |
| `docs/` | Architektur und interne ABI | [`docs/kernel_architecture_de.md`](docs/kernel_architecture_de.md) (Entwurf) |

## Regeln

- Der Code ist eigenständig geschrieben. Er stimmt mit keinem fremden Kernel überein und wird
  aus keinem übernommen.
- Kommentare und Dokumentation sprechen vom Q9-System. Namen von Diensten und Fehlern:
  `Q$Name` / `QErr$Name` im Text, `Q9_SVC_…`, `Q9_IO_…`, `Q9_ERR_…` im Code; die Nummern legt
  die Q9-Schnittstelle fest, damit bestehende Programme laufen.
- Gemeinsamer Code kommt nach `kernel_common/`; CPU-Abhängiges in die CPU-Verzeichnisse, im
  gemeinsamen Code nur sparsam mit `#ifdef`. Was nach `kernel_common/` wandert, folgt den
  offenen Entscheidungen in [`docs/kernel_architecture_de.md`](docs/kernel_architecture_de.md),
  Abschnitt 21.
