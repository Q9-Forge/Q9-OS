# Q9-Dateimanager

[Englische Version](README.md)

Jede Dateimanagerfamilie hat einen eigenen Ordner. IOMan leitet Pfadoperationen
an den zuständigen Dateimanager weiter. Dieser nutzt den gewählten Gerätetreiber.
FATFM verarbeitet beispielsweise FAT32-Verzeichnisse und Dateidaten, während
der [Blocktreiber](../driver/block/) Sektoren liest und schreibt.

| Ordner | Modul | Aufgabe |
| --- | --- | --- |
| [dhf/](dhf/dhfmgr.c) | `dhfmgr` | Hostdateien über das [DHF-Gerät](../driver/remote/dhf/) |
| [fatfm/](fatfm/README.md) | `fatfm` | FAT32-Datenträger auf SD und SATA |
| [pipe/](pipe/README_de.md) | `pipeman` | Pipes zwischen Prozessen |
| [q9wm/](q9wm/README_de.md) | `q9wm` | Bitmap-Fenster des Grafikgeräts (in Planung) |
| [rbf/](rbf/README_de.md) | `rbf` | Datenträger im RBF-Format |
| [rfm/](rfm/README.md) | `rfm` | Entfernte Dateien über DriveWire |
| [scf/](scf/README_de.md) | `scf` | Zeichenströme und Terminaloptionen |
| [sound/](sound/README.md) | `sndfm` | Audioströme und Mischereinstellungen für `/snd` |

Gemeinsamer Code, plattformspezifische Anbindungen und Tests eines Managers
gehören in seinen Ordner. Der Gerätezugriff gehört nach
[driver/](../driver/README_de.md). Der [68K-Build](q9makefile) führt die mit
QCC gebauten Manager auf. Die übrigen Plattformen wählen ihre Module in den
jeweiligen Build-Skripten aus.

Die gemeinsamen Hosttests im Stammverzeichnis mit
`sh manager/tests/run_shared_io_tests.sh` ausführen. Der
[68K-Integrationstest](tests/run_io_chain_test.sh) prüft RBF, SCF und die
Zeichentreiber im Emulator.
