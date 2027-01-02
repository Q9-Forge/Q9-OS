# q9sh

Interaktive Kommandozeilen-Shell und Prozedurdatei-Interpreter für Q9-OS.

## Aufruf

```text
q9sh [-t] [-x] [-p[=prompt]] [Datei]
```

## Optionen

| Option | Bedeutung |
| --- | --- |
| `-t` / `-nt` | Ausgabe jeder ausgeführten Kommandozeile ein- oder ausschalten |
| `-x` / `-nx` | Prozedurdateien beim ersten Fehler abbrechen (nur nicht-interaktiv) |
| `-p` / `-np` | Interaktive Eingabeaufforderung ein- oder ausschalten |
| `-p=<Text>` | Standard-Prompt setzen (wird von `PROMPT` überschrieben) |

## Eingebaute Kommandos

| Kommando | Bedeutung |
| --- | --- |
| `chd [Verz]` / `cd [Verz]` | Aktuelles Datenverzeichnis wechseln (Standard: `$HOME`) |
| `chx [Verz]` | Aktuelles Ausführungsverzeichnis wechseln |
| `setup` (Q9 runtime) | Zeigt Konsoleneinstellungen und verfügbare Netzwerkprogramme an. `setup path` oder `setup simple` wählt die Eingabeaufforderung. `setup delete` oder `setup erase` ändert die Funktion von DEL. `setup -0600` setzt TZOFFSET, die Uhr bleibt auf UTC. `setup save` erstellt /dd/SYS/setup.cfg für weitere interaktive Shells. `setup reset` entfernt die Datei. Auf RAM-Disks gehen die Einstellungen beim Neustart verloren. |
| `echo [Text ...]` | Argumente auf der Standardausgabe ausgeben |
| `set [NAME[=WERT]]` | Alle Variablen anzeigen oder Variable setzen (`NAME=WERT` oder `NAME WERT`) |
| `setenv NAME [WERT]` | Umgebungsvariable setzen (`NAME=WERT` oder `NAME WERT`) |
| `unset NAME` / `unsetenv NAME` | Umgebungsvariable löschen |
| `env` / `printenv` | Alle Umgebungsvariablen auflisten |
| `history` | Gespeicherten Befehlsverlauf anzeigen |
| `resize` | Terminalgröße per ANSI-DSR abfragen und `TERMROWS` sowie `TERMCOLS` aktualisieren |
| `profile <Datei>` | Prozedurdatei in der aktuellen Shell ausführen (übernimmt `chd` und `set`) |
| `w` / `wait` | Auf Beendigung von Hintergrundprozessen warten |
| `kill <pid>` | Prozess anhand seiner Prozess-ID beenden |
| `ex <Kmd> [Args ...]` | Aktuelle Shell durch `<Kmd>` ersetzen |
| `help` | Kurzübersicht der eingebauten Kommandos anzeigen |
| `ver` | Version von `q9sh` ausgeben |
| `exit` / `logout` | Shell beenden |

## Umgebungsvariablen

| Variable | Bedeutung |
| --- | --- |
| `PATH` | Durch Doppelpunkt (`:`) getrennte Suchverzeichnisse für Kommandos und Skripte |
| `PROMPT` | Prompt-Vorlage mit dynamischen Platzhaltern (siehe unten) |
| `HOME` | Standardverzeichnis für `chd` / `cd` ohne Argumente |
| `HOSTNAME` / `HOST` | Rechnername für `\h`, `%h`, `$HOST` und `$HOSTNAME` |
| `USER` | Benutzername für `\u` und `%u` (Standard: `q9`) |
| `PWD` | Aktuelles Arbeitsverzeichnis für `PROMPT` und Befehlsargumente |
| `SHELL` | Name der aktiven Shell (`q9sh`) |
| `TERM` | Pfad des Terminalgeräts (Standard: `/term`) |
| `TERMROWS` / `TERMCOLS` | Höhe und Breite des Terminals in Zeichen, automatisch per ANSI-DSR oder `resize` aktualisiert |
| `LANGUAGE` | Bevorzugte Sprache für `man` (z. B. `DE`, `EN`) |
| `LANGDEFAULT` | Rückfallsprache für `man` (standardmäßig auf `EN` gesetzt) |

## Prompt-Platzhalter

Ist `PROMPT` gesetzt, ersetzt `q9sh` vor jeder Eingabeaufforderung folgende Platzhalter:

| Platzhalter | Ersetzung |
| --- | --- |
| `\w`, `%w`, `\p` | Vollständiges aktuelles Arbeitsverzeichnis |
| `\W`, `%W` | Basisname des aktuellen Arbeitsverzeichnisses |
| `\h`, `%h` | Rechnername (`HOSTNAME`, `HOST` oder Plattformname) |
| `\u`, `%u` | Benutzername (`USER`, Standard: `q9`) |
| `\$`, `\\`, `%%` | Literales `$`, `\` oder `%` |
| `$VAR` | Wert der Umgebungsvariablen `VAR` (`$PWD`, `$HOST`, `$HOSTNAME` usw.) |

## Verlauf und Zeileneditierung

In interaktiven Sitzungen speichert `q9sh` die zuletzt eingegebenen Kommandos in einem Ringpuffer (ohne Leerzeilen und direkte Wiederholungen). Das Kommando `history` listet alle Einträge auf.

| Taste | Aktion |
| --- | --- |
| `Pfeil hoch` / `Ctrl-P` | Vorherigen Eintrag aus dem Verlauf laden |
| `Pfeil runter` / `Ctrl-N` | Nächsten Eintrag laden oder eigenen Entwurf wiederherstellen |
| `Pfeil links` / `Ctrl-B` | Cursor ein Zeichen nach links |
| `Pfeil rechts` / `Ctrl-F` | Cursor ein Zeichen nach rechts |
| `Pos1` / `Ctrl-A` | Cursor an den Zeilenanfang |
| `Ende` | Cursor an das Zeilenende |
| `Backspace` | Zeichen vor dem Cursor löschen |
| `Entf` / `Ctrl-D` | Zeichen unter dem Cursor löschen (bei leerer Zeile: Shell beenden) |
| `Ctrl-K` | Bis zum Zeilenende löschen |
| `Ctrl-U` | Gesamte Eingabezeile leeren |
| `Ctrl-C` / `Ctrl-E` | Laufendes Programm abbrechen (Interrupt / Quit, einstellbar mit `tmode intr=` und `quit=`); am Prompt die Eingabe verwerfen |

## Tab-Vervollständigung

Die `Tab`-Taste vervollständigt das Wort vor dem Cursor:

- An Kommandoposition (erstes Wort der Zeile oder nach `;`, `|`, `!`) vervollständigt `q9sh` eingebaute Kommandos, Programme im Ausführungsverzeichnis sowie Einträge aus `PATH`.
- An Argumentposition (oder sobald das Wort `/` enthält) vervollständigt `q9sh` Datei- und Verzeichnisnamen im Zielverzeichnis und hängt an Verzeichnisse automatisch `/` an.
- Bei einem eindeutigen Treffer wird direkt ergänzt; bei mehreren Treffern ergänzt `q9sh` das längste gemeinsame Präfix und listet alle Kandidaten auf.

## Syntax, Platzhalter und Umleitungen

- **Wildcards & Variablen:** Ungeschütztes `*` und `?` werden gegen Dateien im Zielverzeichnis erweitert; `$VAR` setzt Umgebungsvariablen ein (außer bei `set`/`setenv`/`unset`/`unsetenv`).
- **Verkettung:** `a ; b` führt nacheinander aus, `a &` startet im Hintergrund (Ausgabe `+pid`), `a | b` oder `a ! b` leitet Ausgaben per Pipe weiter.
- Bei Umleitungen stehen `/0`, `/1` und `/2` für Standardeingabe, Standardausgabe und Standardfehlerausgabe.
- In einer Prozedur übernimmt `Befehl </1` den aktuellen Ausgabepfad als Eingabe für diesen Befehl. Dazu muss Pfad 1 lesbar sein. Danach liest die Shell die nächste Zeile der Prozedur.
- **Umleitungen:** `<Datei` (stdin), `>Datei` / `>-Datei` / `>+Datei` (stdout anlegen / überschreiben / anhängen), `>>Datei` (stderr), `>>>Datei` (stdout+stderr), `<>Datei` (stdin+stdout), `<>>>Datei` (alle drei).
- **Kommentare:** Zeilen, die mit `*` beginnen, werden ignoriert.

## Beispiele

```text
set PROMPT \u@\h:\w$ 
set PATH /dd/CMDS:/dd/CMDS_QCC
set LANGUAGE DE
resize
history
man dir | more
```
