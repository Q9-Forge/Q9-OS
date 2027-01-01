# sntp

Stellt die Uhr nach einem Zeitserver.

## Aufruf

```text
sntp [host|enable|disable]
```

## Optionen

| Option | Beschreibung |
| --- | --- |
| `host` | Zeitserver, sonst `time.google.com`. |
| `enable` | Stellt die Uhr künftig bei jedem Start. |
| `disable` | Schaltet das wieder ab. |
| `-?` | Zeigt die Aufrufsyntax. |

## Beschreibung

`sntp` holt die Zeit (UTC) aus dem Netz. Ist die Uhr bereits gestellt und weicht sie mehr als 300 Sekunden ab, ändert `sntp` sie nicht. Der Pi 400 hat keine Uhr, die ohne Strom weiterläuft. `enable` und `disable` ändern die Datei `/dd/startup`.

## Beispiele

```text
sntp
sntp 192.168.1.1
sntp enable
```

## Siehe auch

`date`, `setime`
