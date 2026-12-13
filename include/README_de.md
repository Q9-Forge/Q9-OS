# Gemeinsame Q9-Schnittstellen

[English](README.md)

Die Wahl der Header richtet sich nach der Schnittstelle des Moduls.
Die Dateien mit der Endung `_32.h` beschreiben die gemeinsame 32-Bit-ABI
mit Parameterblöcken für x86 und ESP32. Beide Plattformen prüfen die
Feldpositionen beim Übersetzen. Das Synchronwort hängt von der Plattform ab.

| Header | Schnittstelle |
| --- | --- |
| [q9errno.h](q9errno.h) | Gemeinsame Fehlernummern |
| [q9block_manager.h](q9block_manager.h) | Startparameter für native Blockgeräte-Manager |
| [q9sound.h](q9sound.h) | Statuscodes für Klangformat, Ausgangswahl und Lautstärke |
| [q9selector.h](q9selector.h) | Kennung für nummerierte Deskriptorvorlagen der Parameterblock-ABI |
| [q9module_32.h](q9module_32.h) | Modulkopf, Typ, Attribute, Zugriff und Prüffelder |
| [q9io_32.h](q9io_32.h) | Gerätedeskriptoren, Gerätetabelle, Pfade und Prozess-I/O |
| [q9fman_32.h](q9fman_32.h) | Reihenfolge der Einsprünge in den Dateimanager |
| [q9iosvc_32.h](q9iosvc_32.h) | Dienstnummern und auf zwei Byte gepackte Parameterblöcke |
| [q9io_abi.h](q9io_abi.h) | Gemeinsame Operationscodes und Ergebnisse mit fester Feldbreite |
| [q9driver.h](q9driver.h) | Treiberinstanzen, Dienste und Operationen |
| [q9char.h](q9char.h) | Start, Rückrufe und Lebensdauer der Zeichentreiber |
| [q9block.h](q9block.h) | Anbindung eines Blockgeräts an eine Treiberinstanz |
| [q9scf_native.h](q9scf_native.h) | Native SCF-Dateioperationen auf ARM64 und RV64 |
| [q9scfdrv.h](q9scfdrv.h), [q9rbfdrv.h](q9rbfdrv.h) | 32-Bit-Sprungtabellen für Zeichen- und Blocktreiber |

[IOMan](../ioman/README_de.md) beschreibt die Zuordnung zu den Plattformen.
