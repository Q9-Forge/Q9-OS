# Q9-Gerätetreiber

[Englische Version](README.md)

Die Treiber sind nach ihrer Aufgabe geordnet. Ein Laufwerk stellt Sektoren
bereit. RBF und FATFM interpretieren deren Inhalt. Laufwerkstreiber gehören
daher auch dann nach [block/](block/), wenn derzeit nur ein Dateimanager sie nutzt.

| Ordner | Aufgabe |
| --- | --- |
| [block/](block/) | Laufwerke, Flash- und RAM-Speicher |
| [scf/](scf/) | Zeichengeräte einschließlich serieller Schnittstellen und Konsolen |
| [video/](video/) | Bildschirmausgabe und Fensterverwaltung |
| [sound/](sound/) | Audioausgabe |
| [usb/](usb/README.md) | USB-Hosts und Geräteklassen |
| [remote/](remote/) | Entfernte Geräte |
| [rtc/](rtc/), [timer/](timer/) | Echtzeituhren und Zeitgeber |
| [system/](system/) | Plattformdienste |

## Blocktreiber

| Familie | Gemeinsamer Code | Plattformspezifischer Code |
| --- | --- | --- |
| [AHCI](block/ahci/README.md) | SATA-Steuerung in `ahci/common/` | `ahci/pc/` für PCI-Erkennung, DMA und Q9-Modul |
| ATA | Registerprotokoll in `ata/common/` | `ata/x86/` für Portzugriff und Q9-Modul |
| SD | SDHCI-Übertragung in `sd/common/` | `sd/pi400/` für Registerzugriff und Firmware-Aufrufe |
| Speicher | Sektorzugriff in `mapped/common/` | `mapped/x86/` für den Moduleinstieg und `mapped/esp32/` für Flash-Schreibzugriffe |
| [QATA](block/qata/README_de.md) | Eigene 68K-Implementierung | `qata/` enthält das QCC-Modul und seine Tests |

Die Pfade beziehen sich auf `driver/block/`. Familienübergreifende Funktionen
wie die GPT-Prüfung gehören nach `block/common/`. Tests liegen jeweils im
Unterordner `tests/` der Familie. Die gemeinsamen Hosttests im Stammverzeichnis
mit `sh manager/tests/run_shared_io_tests.sh` ausführen.

## Einen Treiber hinzufügen

Native Module in die jeweiligen Ziel-Builds aufnehmen. Für den 68K-Build
mit QCC dem [QATA-Beispiel](block/qata/q9makefile) folgen. Die Ziele `all`,
`test` und `clean` anlegen und den Treiber unter `SUBDIRS` im übergeordneten
Ordner eintragen. Eine neue Geräteklasse in [driver/q9makefile](q9makefile)
registrieren.
