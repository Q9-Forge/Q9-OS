# Q9-Kernel

[English](README.md)

Alle vier modernen Ports kompilieren [core/sources.txt](core/sources.txt).
[core/](core/README.md) enthält die gemeinsame Modulprüfung, Speicherverwaltung
und Systemdienste. Je zwei Ports teilen sich die Prozessverwaltung und die
Implementierung der Systemaufrufe.

| Aufrufkonvention | Implementierung | CPU- und Board-Unterstützung |
|---|---|---|
| 32-Bit-Parameterblöcke | [paramblock/](paramblock/sources.txt) | [x86](ports/x86/README_de.md) und [ESP32](ports/esp32/README.md) |
| 64-Bit-Register | [native/](native/) | [ARM64](ports/arm64/README.md) und [RV64](ports/riscv64/README.md) |

Startcode, Trap-Einstieg, CPU-Kontext und Board-Initialisierung gehören in
`ports/`. Der [68K-Kernel](kernel_68k/README_de.md) bleibt eigenständig.
[tools/q9build](../tools/q9build/) enthält die Werkzeuge zum Erstellen der
Module. Programme verwenden [lib/q9rt](../lib/q9rt/README.md).

Die [Architekturbeschreibung](docs/kernel_architecture_de.md) erläutert die
internen Schnittstellen. Gemeinsame Tests liegen in [tests/](tests/).

## Regeln

- Der Code ist eigenständig geschrieben. Er stimmt mit keinem fremden Kernel überein und wird
  aus keinem übernommen.
- Kommentare und Dokumentation sprechen vom Q9-System. Namen von Diensten und Fehlern:
  `Q$Name` / `QErr$Name` im Text, `Q9_SVC_…`, `Q9_IO_…`, `Q9_ERR_…` im Code; die Nummern legt
  die Q9-Schnittstelle fest, damit bestehende Programme laufen.
