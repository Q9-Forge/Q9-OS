# q9sh-Testskripte

Englische Fassung: [README.md](README.md)

Prozedurdateien und bash-Skripte für den Shell-Test. Im Image liegen sie in `/dd/SCR`, mit
CR-Zeilenenden; `startup.q9sh` ersetzt `SYS/startup`. Hilfsdateien landen in `/dd/TMP`.

| Datei | Prüft |
|---|---|
| `abort`, `noabort` | Abbruch beim ersten Fehler (`-x`, Vorgabe) oder weiterlaufen (`-nx`) |
| `topt` | `-t` zeigt jede Zeile an |
| `redir` | alle Umleitungsformen und eine Pipe |
| `chdsub`, `setp` | `chd` in einer Kind-Shell bleibt dort; mit `profile` erreicht es den Aufrufer |
| `envt`, `envsub`, `envleak`, `showenv.sh` | Umgebungsbefehle, Vererbung an q9sh- und bash-Kinder, kein Rückfluss |
| `coll.sh` | bash: Funktionen, case, Schleifen, Argumente, Befehlsersetzung, Here-Dokument, Exit-Status |
| `startup.q9sh`, `stsub` | startup in Prozedurdatei-Schreibweise, Prozedurdatei per Name, Hintergrund-Job auf `/nil` |

Das Prüfprogramm, das das Image baut und die Ausgabe prüft, kommt mit den Image-Werkzeugen.
