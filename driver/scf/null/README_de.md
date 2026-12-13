# SCF-Nulltreiber

[English](README.md)

Die Abbilder für x86 und ESP32 verwenden [`/null`](../../../tools/image/common/desc_n0.S).
Das 68K-Minimalabbild verwendet `/nil`. Lesen meldet Dateiende. Schreiben
verwirft die Daten und meldet Erfolg.

| Plattform | Quelltext | Bau in diesem Verzeichnis |
| --- | --- | --- |
| x86 | [Gemeinsamer C-Treiber](q9null.c) und [x86-Einstieg](../../../kernel/ports/x86/char_entry.S) | `sh ../../../tools/image/x86/build_char.sh nuldrv` erzeugt `../../../tools/image/x86/build/nuldrv/nuldrv` |
| ESP32 | [Gemeinsamer C-Treiber](q9null.c) und [SCF-Adapter](../../../manager/scf/scf_common/char_adapter.c) | Das [ESP32-Skript](../../../kernel/ports/esp32/modules.py) erzeugt `nuldrv` |
| 68K | [68K-Treiber und Einstieg](68k/) | `Q9SDK` setzen und mit `sh build.sh` das Modul `build/null` erzeugen |

Der 68K-Treiber bearbeitet GetStat und SetStat direkt und akzeptiert nur `SS_Opt`.
