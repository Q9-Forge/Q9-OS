# include

Schnittstellen-Definitionen des Q9-Systems, die Kernel, I/O-Manager,
Dateimanager und Treiber gemeinsam benutzen. Eine Datei je CPU, wo Layouts
oder Nummern abweichen; die Namen sind auf jeder CPU gleich.

English version: [README.md](README.md)

| Datei | Inhalt |
|---|---|
| `q9module_x86.h` | Modulkopf aller Module, Modultypen, Sprachen, Attribute, Zugriffsrechte, Konstanten der Kopfprüfung |
| `q9io_x86.h` | I/O-Schnittstelle für 32-Bit-x86: Gerätetypen, Gerätedeskriptor-Teil, Geräteeintrag, Pfaddeskriptor-Kopf, I/O-Prozessdeskriptor, Alias-Liste, Interrupt-Polling-Eintrag |
| `q9fman_x86.h` | Dispatch-Tabelle eines Dateimanagers (Reihenfolge der 16 Einstiege) |
| `q9iosvc_x86.h` | Nummern der I/O-Dienste (128–167) und ihre Parameterblöcke, auf 2 Byte gepackt: Offsets und Strukturen |

Layouts und Nummern gehören zur Q9-Schnittstelle: bestehende Programme und
Module hängen davon ab, sie dürfen sich nicht ändern. `q9io_x86.h` prüft
jeden Offset beim Übersetzen (C11, Ziel i386).
