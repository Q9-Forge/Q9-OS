# 68K-Shelltests für q9sh und Bash

[English](README.md)

Die Tests benötigen Expect, das Werkzeug `os9`, einen Emulator und ein
[68K-Minimalabbild](../../../../tools/image/README_de.md) mit Bash.
Die Pfade im folgenden Beispiel anpassen und den Befehl im
Stammverzeichnis von Q9-OS ausführen.

```sh
OS9=/path/to/os9 bash tools/image/tests/script_test.sh /path/to/emulator /tmp/min.hda /tmp/q9sh.log
```

Das [Skript](../../../../tools/image/tests/script_test.sh) kopiert das Abbild
nach `/tmp/q9sh.log.img`, legt die Testdateien mit CR-Zeilenenden in
`/dd/SCR` ab und ersetzt `/dd/SYS/startup` in der Kopie durch `startup.q9sh`.
[Expect](../../../../tools/image/tests/script_test.exp) prüft die Ausgabe.
Das Skript löscht die Kopie beim Beenden. Das Protokoll bleibt erhalten.

| Datei | Prüft |
|---|---|
| `abort`, `noabort` | Abbruch beim ersten Fehler (`-x`, Vorgabe) oder weiterlaufen (`-nx`) |
| `topt` | `-t` zeigt jede Zeile an |
| `redir` | alle Umleitungsformen und eine Pipe |
| `chdsub`, `setp` | `chd` in einer Kind-Shell bleibt dort. Mit `profile` erreicht es den Aufrufer |
| `envt`, `envsub`, `envleak`, `showenv.sh` | Umgebungsbefehle, Vererbung an q9sh- und bash-Kinder, kein Rückfluss |
| `coll.sh` | Bash — Funktionen, case, Schleifen, Argumente, Befehlsersetzung, Here-Dokument, Exit-Status |
| `startup.q9sh`, `stsub` | startup in Prozedurdatei-Schreibweise, Prozedurdatei per Name, Hintergrund-Job auf `/nil` |
