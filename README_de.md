# Q9-OS

Q9-OS ist das Betriebssystem des Q9-Systems: ein eigenständiger,
modularer Kernel für mehrere CPUs, offen für neue Q9-eigene Komponenten.

Q9 führt bestehende Programme und Systemmodule für OS-9/68K und OS-9000
unverändert aus. Q9 enthält keinen Code dieser Systeme; sein Kernel ist
eigenständig geschrieben. OS-9 und OS-9000 sind Marken ihrer jeweiligen
Inhaber.

English version: [README.md](README.md)

## Aufbau

- [`kernel/`](kernel/README_de.md) — gemeinsamer Kern, ABI-Schichten und CPU-Ports
- [`ioman/`](ioman/README_de.md) — I/O-Manager, Pfadverwaltung und Geräteanbindung
- [`manager/`](manager/README_de.md) — Dateimanager für Datenträger, entfernte Dateien, Terminals, Pipes und Audio
- `driver/` — Gerätetreiber, nach Geräteklasse geordnet (`block/qata` für ATA/CF)
- [`include/`](include/README_de.md) — gemeinsame Schnittstellen-Definitionen (`q9io_32.h`: I/O-Schnittstelle)
- `tools/` — Hilfsprogramme (`mkdesc.py`: Gerätedeskriptoren)
- [`cmds/`](cmds/README_de.md) — Systemstart, Shell und Sitzungen
- [`lib/q9rt/`](lib/q9rt/) — gemeinsame Laufzeitbibliothek für Q9-Systemaufrufe

## Bauen

Bestandteile mit einer `q9makefile` werden mit `qmake` aus dem Q9SDK
gebaut, von der Repo-Wurzel oder aus jedem Ordner darunter; jede Ebene
reicht das Ziel an die in `SUBDIRS` eingetragenen Ordner weiter:

```sh
export Q9SDK=/pfad/zum/Q9SDK
qmake             # bauen
qmake test        # bauen und die Tests laufen lassen
qmake clean
```

Der x86-Kernel und der I/O-Manager haben noch eigene Skripte, siehe deren
READMEs.

## Stand

Das Projekt ist in aktiver Entwicklung. Der x86-Kernel bootet in QEMU,
startet Prozesse aus Modulen und bietet den vollständigen Q9-Dienstsatz;
siehe [`kernel/ports/x86/README.md`](kernel/ports/x86/README.md). Die Anleitung für 68K steht im [68K-Verzeichnis](kernel/kernel_68k/README_de.md).

## Lizenz

MIT, siehe [LICENSE](LICENSE).
