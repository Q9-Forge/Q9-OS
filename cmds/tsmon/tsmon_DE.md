# tsmon

Überwacht ein Terminal und startet dort die Anmeldung.

## Aufruf

```text
tsmon [-1] [gerät]
```

## Optionen

| Option | Beschreibung |
|--------|--------------|
| `gerät` | Zu überwachendes Terminal, zum Beispiel `/t0`. Vorgabe ist das aktuelle. |
| `-1` | Endet nach einer Sitzung. |
| `-?` | Zeigt die Aufrufsyntax. |

## Beschreibung

`tsmon` wartet auf die Eingabetaste und startet dann `login`. Nach dem Ende der Sitzung wartet es auf die nächste. Für weitere Terminals wird es je einmal im Hintergrund gestartet.

Auf den 64-Bit-Systemen startet das System `tsmon` auf der Konsole von selbst, sobald es Benutzerkonten gibt. SSH-Sitzungen brauchen kein `tsmon`, der SSH-Dienst startet `login` dort selbst.

## Beispiele

```text
tsmon /t0 &
```

## Siehe auch

login, passwd
