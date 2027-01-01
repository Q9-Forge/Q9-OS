# wifiprobe

Prüft das WLAN-Funkmodul, ohne sich mit einem Netz zu verbinden.

## Aufruf

```text
wifiprobe
```

## Optionen

| Option | Beschreibung |
|--------|--------------|
| `-?` | Zeigt die Aufrufsyntax. |

## Beschreibung

`wifiprobe` lädt die per USB vom Mac gesendete Funk-Firmware (`update_tool.py wifi-trial`), prüft sie, startet das Funkmodul und sucht passiv nach Netzen. Angezeigt wird nur die Anzahl gefundener Zugangspunkte. Es werden keine Zugangsdaten abgefragt und nichts auf die Karte geschrieben.

## Beispiele

```text
wifiprobe
```

## Siehe auch

`wifijoin`
