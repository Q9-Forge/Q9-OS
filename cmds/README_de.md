# Systemstart, Shell und Sitzungsprogramme von Q9

[English](README.md)

Jedes Programm hat ein eigenes Verzeichnis mit einer gleichnamigen C-Datei.
Wo die 68K-ABI eine eigene Implementierung erfordert, liegt diese im
Unterverzeichnis `68k/`. Alle Plattformen verwenden denselben Shell-Quelltext.

| Programm | Quelltext | Aufgabe |
|---|---|---|
| `sysgo` | [gemeinsam](sysgo/sysgo.c) · [68K](sysgo/68k/sysgo.c) | Führt die Startdatei aus und startet die Konsolen-Shell. |
| `q9sh` | [alle Plattformen](q9sh/q9sh.c) | Führt interaktive Befehle und Prozedurdateien aus und unterstützt Umleitungen, Pipes und Hintergrundprozesse. |
| `tsmon` | [gemeinsam](tsmon/tsmon.c) · [68K](tsmon/68k/tsmon.c) | Wartet auf eine Eingabe am Terminal und startet `login`. |
| `login` | [32 Bit](login/login.c) · [64 Bit](login/native/login.c) · [68K](login/68k/login.c) | Prüft die Anmeldedaten anhand von `/dd/SYS/password`, richtet die Sitzung ein und startet die Shell des Benutzers. |
| `su` | [64 Bit](login/native/login.c) und [68K-Login](login/68k/login.c) mit `Q9_SU` | Startet eine Shell unter einer anderen Benutzerkennung. |
| `passwd` | [64 Bit](passwd/passwd.c) | Ändert Kennwörter, legt Konten an und entfernt sie. |

ARM64 und RV64 bauen `sysgo` und `q9sh`, x86 und ESP32 zusätzlich `login`
und `tsmon`, der Pi 400 und der x86-64-Desktop außerdem `su` und `passwd`.
Diese beiden speichern [Kennwort-Hashes](../lib/account/account.h) und verlangen
auf der Konsole eine Anmeldung, sobald `/dd/SYS/password` existiert. Der Pi 400 mit SD-Karte und x86 mit SATA verwenden `/dd/startup`.
Die Vorgabe im gemeinsamen [sysgo](sysgo/sysgo.c) ist `/dd/SYS/startup`.
Der [Shell-Start auf dem 68K](docs/shells_de.md) beschreibt die Auswahl von
Bash und den 68K-Parameterblock.

[Laufzeitbibliothek und Einstiegscode](../lib/q9rt/README.md) liegen in
`lib/q9rt/`. Zu den [Kerneltests](../kernel/tests/programs/) gehören `fault`
und `probe`. Die Dienstprogramme stammen aus dem benachbarten Repository
Q9-Tools. Mit `Q9_TOOLS_ROOT` lässt sich ein anderer Pfad wählen.

## Bauen im Stammverzeichnis von Q9-OS

Das Skript der jeweiligen Plattform übersetzt die Programme und erstellt
die Module. Für jede Plattform genügt die entsprechende Zeile.

```sh
Q9A_BOARD=pi400 Q9A_BOOT_SOURCE=sd sh kernel/ports/arm64/build.sh
sh kernel/ports/riscv64/build.sh
python3 kernel/ports/esp32/build_all.py
sh tools/image/x86/mk_x86_image.sh
```

Das [68K-Skript](build.sh) schreibt die Programme nach `cmds/build/`.
Ohne Programmnamen baut es zusätzlich `tmode`, `xmode` und `mkdatmod` aus
Q9-Tools. Mit `OUT` lässt sich das Ausgabeverzeichnis ändern.

```sh
export Q9SDK=/pfad/zum/Q9SDK
sh cmds/build.sh
sh cmds/build.sh login su
```

## Tests

`sh tools/image/x86/test_x86_image.sh` prüft das x86-Abbild einschließlich
Shell und Anmeldung. Die [68K-Shelltests](q9sh/tests/scripts/README_de.md)
laufen auf einer temporären Kopie eines Minimalabbilds.
