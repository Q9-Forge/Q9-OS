# Shells: q9sh, bash und die Startparameter

Englische Fassung: [shells.md](shells.md)

Das Q9-System startet mit zwei Shells:

- **q9sh** (`cmds/q9sh/`): unsere Shell für Prozedurdateien (`*`-Kommentare, `!` als Pipe,
  eingebaute Befehle `chd`/`chx`). Führt `SYS/startup` in dieser Schreibweise und jede
  Prozedurdatei aus.
- **bash 1.12**: der fremde 68k-Port von GNU bash 1.12 (N. Berzen, 1993, GPL), nur als
  Binärmodul in Q9-Tools (`System/bash_v1.12.10/bash`), unverändert. Konto- und Konsolen-Shell.

## Parameterblock für Programme (argv-Block)

`Q$Fork` übergibt einen Parameterbereich. Gewöhnliche Programme (Startcode `q9_start` der
qclib) lesen nur die Kommandozeile bis zum ersten NUL oder CR. bash startet nur mit dem
**argv-Block** richtig; die reine Kommandozeilenform ist in diesem Port defekt und endet sofort
mit einer Stacküberlauf-Meldung (auf anderen Kerneln genauso). `q9_mkparam()` in
`cmds/lib/q9param.c` baut den Block; login, su, sysgo und q9sh starten ihre Kinder damit.

Der Block hat gerade Länge und endet mit einem Null-Langwort. Offsets gelten relativ zum
Blockanfang (A5 beim Programmstart):

| Teil | Inhalt |
|---|---|
| Kommandozeile | Argumente mit je einem Leerzeichen, dann `\0\r`; ohne Argumente nur `\r` |
| Umgebung | `NAME=Wert`, durch Leerzeichen getrennt, der letzte mit `\0`; auf gerade Adresse auffüllen |
| Programmname | `$FC $00`, Langwort = Offset des Namens, Name mit `\0`, auffüllen, `\r` |
| Tabellen (Langwörter) | Platz für argv[0] = 0, Platz für Argument 1 = 0 (nur wenn vorhanden), Offsets der Argumente 2..n, **0**, Offsets der Umgebungsstrings, **0** (Blockende) |

Der Leser geht die Tabellen vom Ende rückwärts durch, macht aus jedem Offset eine Adresse und
schreibt vor jeden String ein NUL (aus den Leerzeichen werden Stringenden). Argument 1 liegt
immer bei Offset 0 und steht deshalb nicht in der Tabelle. Ohne Argumente darf das Langwort
vor dem argv[0]-Platz nicht 0 sein; dafür sorgt das abschließende `\r` des Namens.

login und su geben `HOME`, `USER`, `SHELL` und `PATH` mit.

## Was bash von den Dateimanagern braucht

bash bildet das aktuelle Verzeichnis selbst (`getwd`): Sie öffnet `.`, `..`, `../..` und
vergleicht Felder der Pfadoptionen (`SS_Opt`). Die Dateimanager müssen sie füllen:

| Feld (RBF-Pfaddeskriptor) | Inhalt |
|---|---|
| `PD_FD` (`$B6`) | Byteadresse des Dateideskriptors (LSN × Sektorgröße) |
| `PD_DFD` (`$BA`) | Byteadresse des Dateideskriptors des Verzeichnisses |
| `PD_DCP` (`$BE`) bei `.` | 32 (zweiter Verzeichniseintrag) |
| `PD_Name` (`$E0`) | letzte Pfadkomponente |

Bei SCF-Pfaden steht im Optionsbereich bei `$1C` (Pfaddeskriptor `$9C`, `PD_TBL`) die Adresse
des Gerätetabelleneintrags. Für Hintergrund-Jobs öffnet bash `/nil` als Standardeingabe; das
Image braucht dafür den Deskriptor `nil` (SCF auf dem Null-Treiber).

## sysgo: welche Shell

sysgo (`cmds/sysgo/`) prüft, ob das Modul `bash` im Speicher oder im Ausführungsverzeichnis
liegt:

- `SYS/startup` läuft über bash, wenn das erste Zeichen `#` ist, sonst über q9sh (als
  Standardeingabe). Ein vorhandenes startup in Prozedurdatei-Schreibweise läuft so
  unverändert.
- Danach startet die Konsolen-Shell (bash, wenn vorhanden, sonst q9sh) und wird neu
  gestartet, wenn sie endet.

Beide bekommen den argv-Block mit `HOME=/dd`, `USER=super`, `SHELL=bash`, `PATH=/dd/CMDS`. Die
Konsole läuft als super (Prompt `bash# `). Aus bash heraus startet man eine Prozedurdatei mit
`q9sh datei`; bash würde sie sonst als eigenes Skript lesen.

## q9sh

| Form | Wirkung |
|---|---|
| `<f`, `>f` | Eingabe; Ausgabe neu anlegen (`QErr$CEF`, wenn vorhanden) |
| `>-f`, `>+f` | Ausgabe überschreiben bzw. anhängen |
| `>>f` (`>>-`, `>>+`) | Fehlerausgabe |
| `>>>f`, `<>f`, `<>>>f` | Ausgabe und Fehler; Ein- und Ausgabe; alle drei |
| `a ! b` | Pipe |
| `setenv`, `unsetenv`, `printenv` | Umgebung; Kinder bekommen sie im argv-Block |
| Name einer Textdatei | Prozedurdatei in einer Kind-Shell (Ausführungsverzeichnis, PATH, Datenverzeichnis) |
| `-t`, `-x`/`-nx`, `-p`, `set` | Optionen; `-x` (Abbruch beim ersten Fehler) gilt außerhalb des Terminals |
| `profile`, `ex`, `kill`, `w`, `wait`, `chd`, `chx` | eingebaut |

q9sh holt seine Umgebung aus dem eigenen argv-Block: Der Startcode legt `argv[0]` direkt unter
den Parameterbereich, und q9sh sucht von dort die Marke `$FC $00` mit dem passenden Namen.

Nicht umgesetzt: Wildcards (`*`, `?`); `#nK` und `^n` werden angenommen, aber nicht
ausgewertet.

## Verhalten, das kein Fehler ist

- `wait` meldet nach einem Hintergrund-Job `wait: Unknown error 0`, ohne Job „Bad Path Number“.
- Ein Hintergrund-Job wird als `<pid>` angezeigt.
- `BASH_VERSION` beginnt mit Leerzeichen (`     1.12.12`).
- Ohne `/dd/SYS/errmsg` erscheinen Fehler als „Unknown error n“.

## Testskripte

`cmds/q9sh/tests/scripts/` enthält Prozedurdateien und ein bash-Skript, die Umleitungen,
Abbruchverhalten (`-x`/`-nx`), Vererbung der Umgebung, `profile` und ein startup in
Prozedurdatei-Schreibweise prüfen. Das Prüfprogramm, das sie in ein Image nach `/dd/SCR`
kopiert, kommt mit den Image-Werkzeugen.
