# Q9-Kernel

Englische Fassung: [README.md](README.md)

Kernel des Q9-Systems für mehrere CPUs, mit möglichst viel gemeinsamem C-Code.

| Ordner | Inhalt | Stand |
|---|---|---|
| `kernel_x86/` | Q9-Kernel für 32-Bit-x86 | vorhanden, siehe [`kernel_x86/README_de.md`](kernel_x86/README_de.md) |
| `kernel_esp32/` | Q9-Kernel für Espressif ESP32 | vorhanden, teilt den 32-Bit-Kern mit x86 |
| `kernel_68k/` | Q9-Kernel für 68k | vorhanden, siehe [`kernel_68k/README_de.md`](kernel_68k/README_de.md) |
| `kernel_common/` | gemeinsame Implementierungen und 32-Bit-Kern für x86/ESP32 | Loader-Übergabe, Kaltstart, Prozesse, Traps, Dienste und Manager |
| `docs/` | Architektur und interne ABI | [`docs/kernel_architecture_de.md`](docs/kernel_architecture_de.md) (Entwurf) |

## Regeln

- Der Code ist eigenständig geschrieben. Er stimmt mit keinem fremden Kernel überein und wird
  aus keinem übernommen.
- Kommentare und Dokumentation sprechen vom Q9-System. Namen von Diensten und Fehlern:
  `Q$Name` / `QErr$Name` im Text, `Q9_SVC_…`, `Q9_IO_…`, `Q9_ERR_…` im Code; die Nummern legt
  die Q9-Schnittstelle fest, damit bestehende Programme laufen.
- Gemeinsame Abläufe kommen nach `kernel_common/`; CPU-Mechanismen und Registerabbilder bleiben
  in den Port-Adaptern. x86 und ESP32 wählen `q9x86_port.h` explizit über ihre Include-Pfade aus.
