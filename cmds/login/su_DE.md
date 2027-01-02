# su

Startet eine Shell als anderer Benutzer.

## Aufruf

```text
su [name]
```

## Optionen

| Option | Beschreibung |
|--------|--------------|
| `name` | Benutzername, Vorgabe `super`. |
| `-?` | Zeigt die Aufrufsyntax. |

## Beschreibung

`su` fragt nach dem Kennwort des Kontos und startet dessen Shell im aktuellen Verzeichnis. Der Superuser wird nicht nach einem Kennwort gefragt. `logout` kehrt zur vorherigen Shell zurück.

## Beispiele

```text
su
su ada
```

## Siehe auch

login, passwd, who
