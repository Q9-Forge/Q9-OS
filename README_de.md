# Q9-OS

Q9-OS ist das Betriebssystem des Q9-Systems: ein eigenständiger,
modularer Kernel für mehrere CPUs, offen für neue Q9-eigene Komponenten.

Q9 führt bestehende Programme und Systemmodule für OS-9/68K und OS-9000
unverändert aus. Q9 enthält keinen Code dieser Systeme; sein Kernel ist
eigenständig geschrieben. OS-9 und OS-9000 sind Marken ihrer jeweiligen
Inhaber.

English version: [README.md](README.md)

## Aufbau

- `kernel/` — der Q9-Kernel
  - `kernel_x86/` — Kernel für 32-Bit-x86
  - `kernel_68k/` — Kernel für 68k (folgt)
  - `kernel_common/` — CPU-unabhängiger Teil für alle Kernel (folgt)
- `ioman/` — I/O-Manager (Modul `ioman`), Prototyp
  - `ioman_common/` — CPU-unabhängiger Teil (vorerst leer)
  - `ioman_68k/` — 68k-Teil
- [`manager/`](manager/README_de.md) — Dateimanager für Datenträger, entfernte Dateien, Terminals, Pipes und Audio
- `driver/` — Gerätetreiber, nach Geräteklasse geordnet (`block/qata` für ATA/CF)
- `include/` — gemeinsame Schnittstellen-Definitionen (`q9io_x86.h`: I/O-Schnittstelle)
- `tools/` — Hilfsprogramme (`mkdesc.py`: Gerätedeskriptoren)
- [`cmds/`](cmds/README_de.md) — Systemstart, Shell, Sitzungen und Kerneltests
- [`lib/q9rt/`](lib/q9rt/) — gemeinsame Laufzeitbibliothek für Q9-Systemaufrufe

CPU-unabhängiger Code kommt nach `kernel_common/`, `ioman_common/` usw.;
CPU-Abhängiges, in C oder Assembler, bleibt in den CPU-Verzeichnissen
(`kernel_68k/`, `ioman_68k/`, ...).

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
siehe [`kernel/kernel_x86/README.md`](kernel/kernel_x86/README.md). Als
Nächstes zieht der 68k-Kernel hierher um.

## Lizenz

MIT, siehe [LICENSE](LICENSE).
