# cmds – Programme des Q9-Systems im Benutzerzustand

Englische Fassung: [README.md](README.md)

Programme der Startkette und des Systems, gebaut nur mit der QCC-Kette und der Q9-C-Bibliothek.

| Programm | Quelle | Aufgabe |
|---|---|---|
| `sysgo` | `sysgo/sysgo.c` | erster Benutzerprozess: führt `SYS/startup` aus (bash oder q9sh nach dem ersten Zeichen), dann die Konsolen-Shell, die bei Ende neu startet |
| `q9sh` | `q9sh/q9sh.c` | gemeinsame Shell für Prozedurdateien: Umleitungen, Pipes, Umgebung, Optionen, eingebaute Befehle |
| `tsmon` | `tsmon/tsmon.c` | wartet an einem Terminal auf Return und startet `login` |
| `login` | `login/login.c` | prüft Name und Passwort gegen `SYS/password`, setzt Benutzer, Priorität und Verzeichnisse, startet die Shell des Kontos |
| `su` | `login/login.c` (`Q9_SU`) | startet eine Shell als anderer Benutzer |
| `tmode` | `tmode/tmode.c` | zeigt oder ändert die Optionen eines Terminalpfades |
| `xmode` | `tmode/tmode.c` (`Q9_XMODE`) | dasselbe für den Gerätedeskriptor |
| `mkdatmod` | `mkdatmod/mkdatmod.c` | packt eine Datei in ein Datenmodul |

`lib/` enthält die Dienstaufrufe für C (`q9os.h`, `q9os_68k.a`) und den Erzeuger des
argv-Blocks (`q9param.c`). Wie die Shells starten und welche Parameter sie bekommen:
[docs/shells_de.md](docs/shells_de.md).

## Bauen

```sh
export Q9SDK=/pfad/zum/Q9SDK
sh build.sh                 # alle Programme nach build/
sh build.sh login su        # einzelne Programme
```

Startcode `q9_start.r` und `qclib.l` kommen aus `$Q9SDK/Q9/68k/LIBS`; globale C-Daten gibt es
je Prozess (`-remotedata`). Die Programme bekommen den Besitzer 0.0 und 8 KB Stack.

## Prüfungen

- Alle Programme sind bytegleich zum Bau des vorigen Repositorys.
- Die Image-Werkzeuge mit den Emulatortests für login, su, tsmon, die Shells und die Skripte in
  `q9sh/tests/scripts/` folgen.
