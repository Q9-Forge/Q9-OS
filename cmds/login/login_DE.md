# login

Meldet einen Benutzer an und startet seine Shell.

## Aufruf

```text
login [name]
```

## Optionen

| Option | Beschreibung |
|--------|--------------|
| `name` | Benutzername für den ersten Versuch. |
| `-?` | Zeigt die Aufrufsyntax. |

## Beschreibung

`login` fragt nach Name und Kennwort und prüft beides anhand von `/dd/SYS/password`. Das Kennwort erscheint beim Tippen nicht auf dem Bildschirm. Nach drei falschen Versuchen endet der Befehl.

Danach gilt die Benutzernummer des Kontos. `login` wechselt in das Benutzerverzeichnis, setzt `HOME`, `USER`, `SHELL` und `PATH` und startet das Programm des Kontos. `logout` beendet die Sitzung.

Solange es keine Kennwortdatei gibt, startet `login` die Shell ohne Rückfrage. Sobald die Datei existiert, verlangt das System auf der Konsole und in SSH-Sitzungen eine Anmeldung. Konten legt `passwd` an.

Auf den 64-Bit-Systemen gilt: Kennwörter stehen nur als Hash in der Datei. Ein Kennwort im Klartext wird nicht angenommen, das Konto ist dann gesperrt.

## Beispiele

```text
login
login ada
```

## Siehe auch

passwd, su, tsmon, who
