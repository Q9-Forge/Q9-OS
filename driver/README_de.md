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
| [AHCI](block/ahci/README.md) | [SATA](block/ahci/ahci.c), [Q9](block/ahci/rbahci.c) | [PCI, DMA](../kernel/ports/x86/port/ahci_host.h) |
| ATA | [PIO](block/ata/pio.h), [Q9](block/ata/ata.c) | [Port I/O](../kernel/ports/x86/port/ata_bus.h) |
| SD | SDHCI-Übertragung in `sd/common/` | `sd/bcm/` für Registerzugriff und Firmware-Aufrufe, `sd/pi400/` und `sd/pi_zero/` für die Board-Initialisierung |
| RAM, Flash | [mapped.c](block/mapped/mapped.c) | [ESP32 Flash](../kernel/ports/esp32/ramflash.c) |
| [QATA](block/qata/README_de.md) | Eigene 68K-Implementierung | `qata/` enthält das QCC-Modul und seine Tests |

Die Pfade beziehen sich auf `driver/block/`. Familienübergreifende Funktionen
wie die GPT-Prüfung gehören nach `block/common/`. Tests liegen jeweils im
Unterordner `tests/` der Familie. Die gemeinsamen Hosttests im Stammverzeichnis
mit `sh manager/tests/run_shared_io_tests.sh` ausführen.

## Gemeinsame Treiberbausteine

- [SC16550](scf/sc16550/README.md) verwendet für RV64 und x86 denselben
  C-Quelltext. Der [x86-Portzugriff](../kernel/ports/x86/port/uart_bus.h)
  kapselt die Interruptsteuerung. Der [SCF-Adapter](../manager/scf/scf_common/char_adapter.c)
  verbindet die [Zeichentreiberschnittstelle](../include/q9char.h) mit der
  32-Bit-ABI für SC16550, den ESP32-UART und den Nulltreiber.
- ATA und Speicherlaufwerke verwenden dieselben [Sektoroperationen](block/common/sector.h).
  Der [32-Bit-Adapter](block/common/block_adapter.c) verwaltet die Benutzer
  jeder Einheit getrennt. Der [x86-Bau](../tools/image/x86/build_block.sh)
  verwendet einen gemeinsamen Einstieg für ATA, RAM und AHCI.
- [WINMAN](video/winman/defaults.h) definiert die Vorgaben für überlappende
  Fenster und Raster. Der [Renderer](video/common/window_display.h) führt die
  gemeinsamen Bildschirmoperationen aus.

## Einen Treiber hinzufügen

Native Module in die jeweiligen Ziel-Builds aufnehmen. Für den 68K-Build
mit QCC dem [QATA-Beispiel](block/qata/q9makefile) folgen. Die Ziele `all`,
`test` und `clean` anlegen und den Treiber unter `SUBDIRS` im übergeordneten
Ordner eintragen. Eine neue Geräteklasse in [driver/q9makefile](q9makefile)
registrieren.
