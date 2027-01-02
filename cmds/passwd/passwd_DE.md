# passwd

Ändert Kennwörter und verwaltet Benutzerkonten.

## Aufruf

```text
passwd [name]
passwd -a name [gruppe.benutzer]
passwd -d name
```

## Optionen

| Option | Beschreibung |
|--------|--------------|
| *(keine)* | Ändert das eigene Kennwort. |
| `name` | Ändert das Kennwort dieses Benutzers (nur Superuser). |
| `-a name` | Legt ein Konto mit Benutzerverzeichnis an (nur Superuser). |
| `gruppe.benutzer` | Benutzernummer des neuen Kontos, Vorgabe ist die nächste freie in Gruppe 1. |
| `-d name` | Entfernt ein Konto (nur Superuser). Die Dateien des Benutzers bleiben erhalten. |
| `-?` | Zeigt die Aufrufsyntax. |

## Beschreibung

`passwd super` legt auf einem neuen System die Kennwortdatei `/dd/SYS/password` mit dem Superuser an. **Ab dem nächsten Start verlangt die Konsole eine Anmeldung.** Ohne diese Datei startet das System wie bisher mit einer offenen Shell. SSH-Sitzungen verlangen sie sofort, zusätzlich zum Schlüssel. Einzelne SSH-Befehle und `scp` brauchen nur den Schlüssel und laufen als Superuser.

Ist das Kennwort des Superusers verloren, lässt sich die Datei mit dem SSH-Befehl `del /dd/SYS/password` löschen oder an einem anderen Rechner von der Karte.

Ein Kennwort braucht mindestens 8 Zeichen und wird zweimal abgefragt. Gespeichert wird nur ein Hash (PBKDF2 mit SHA-256, 100.000 Runden, eigener Zufallswert je Konto).

Benutzerverzeichnisse liegen unter `/c0/HOME`. Dazu muss `/c0` formatiert sein, sonst dient `/dd` als Benutzerverzeichnis.

Die Benutzernummer trennt die Sitzungen. Die Dateisysteme der 64-Bit-Systeme prüfen die Rechte an Dateien aber noch nicht: Jeder angemeldete Benutzer kann die Dateien der anderen lesen und ändern.

## Beispiele

```text
passwd super
passwd -a ada
passwd
passwd -d ada
```

## Siehe auch

format, login, su, who
