# pipe – Pipe-Dateimanager

Englische Fassung: [README.md](README.md)

`pipeman` verbindet Prozesse über einen FIFO im Speicher mit 1024 Bytes:

- `/pipe` öffnet eine neue anonyme Pipe; die Shell nutzt sie für `a ! b`.
- `/pipe/name` tritt der benannten Pipe bei oder legt sie an (Namen bis 28 Zeichen,
  Groß-/Kleinschreibung zählt nicht).
- `Q$Read` kehrt zurück, sobald Daten angekommen sind, `Q$ReadLn` am Zeilenende; Lesen aus
  einer leeren Pipe ohne Schreiber liefert `QErr$EOF`.
- `Q$Write` blockiert, bis alles in der Pipe ist; Schreiben in eine volle Pipe ohne Leser
  liefert `QErr$Write`.
- GetStat: `SS_Ready`, `SS_Size`, `SS_EOF`; SetStat: `SS_SSig` (Signal bei Daten), `SS_Relea`.

## Dateien

| Datei | Inhalt |
|---|---|
| `pipe_common/q9pipe.c` | gemeinsamer 32-Bit-Dateimanager für x86 und ESP32 |
| `tools/image/x86/build_manager.sh`, `pipe_esp32/` | plattformspezifische Moduleinstiege und Kernel-Aufrufe |
| `pipe_68k/q9pipe.c` | der 68k-Dateimanager in C |
| `pipe_68k/q9pipe_68k_entry.a` | Modulkopf, Einsprungtabelle, Kernel-Adapter |
| `build.sh` | Bau mit der QCC-Kette (Modul `build/pipeman`, Besitzer 0.0) |
| `tests/run_pipe_test.sh` | Emulatortest: Boot mit diesem `pipeman`, Login, Pipelines |

## Bauen und testen

```sh
export Q9SDK=/pfad/zum/Q9SDK
sh build.sh
bash tests/run_pipe_test.sh            # Entwicklungskernel; "atomic" als Argument
```

Der Test baut den 68k-Kernel, ersetzt `pipeman` in der Referenz-Bootdatei, bootet im Emulator
und prüft `echo ! grep`, `dir ! grep`, eine lange Übertragung (`dump ! count -l`) und eine
dreistufige Pipeline. `Q9_PIPE_REFERENCE=1` führt denselben Test mit dem Referenzmodul aus.

## Offen

- Der C-Code liest Registerabbild und Pfaddeskriptor des 68k direkt; ein Teil `pipe_common/`
  folgt, sobald eine zweite CPU den Manager braucht.
- Mehr als ein wartender Leser oder Schreiber fragt mit kurzem Schlaf ab, statt geweckt zu werden.
