# wifijoin

Verbindet mit einem WLAN (Pi 400, Pi Zero, ESP32).

## Aufruf

```text
wifijoin [save|auto]
```

## Optionen

| Option | Beschreibung |
|--------|--------------|
| *(keine)* | Verbindet mit dem gespeicherten Profil oder fragt Netzname und Passwort ab, wenn keines vorhanden ist. |
| `save` | Fragt Netzname und Passwort ab, verbindet und speichert das Profil auf der Karte. |
| `auto` | Verbindet mit dem gespeicherten Profil und den Firmwaredateien auf der Karte, ohne Rückfrage. |
| `-?` | Zeigt die Aufrufsyntax. |

## Beschreibung

`wifijoin` lädt die Funk-Firmware, meldet sich mit WPA2 Personal an und holt per DHCP eine Adresse. Auf dem Pi 400 ist das Profil `/dd/ETC/wifi.pmk`; es enthält den Netznamen und den abgeleiteten Schlüssel, nie das Passwort. Ältere Karten führen es als `/dd/SYS/PI400.PMK`; diese Datei gilt, solange die neue fehlt.

Ohne Argument kommt die Firmware per USB vom Mac (`update_tool.py wifi-trial`). Gibt es kein gespeichertes Profil, fragt der Befehl beide Angaben verdeckt ab; Escape bricht ab.

`wifijoin save` arbeitet wie der einfache Aufruf und legt danach die Profildatei exklusiv an und liest sie zur Prüfung zurück. Ein vorhandenes Profil wird nie ersetzt; zum Neueinrichten zuerst löschen.

`wifijoin auto` liest die drei Firmwaredateien aus `/dd/SYS/WIFI` und das gespeicherte Profil. Fehlt eine Datei oder das Profil, scheitert der Befehl ohne Rückfrage und eignet sich damit für `/dd/startup`. Er gehört hinter Befehle, die ohne Netz laufen müssen (etwa `q9ssh daemon &`), weil ein fehlschlagender Befehl das Startskript beendet.

Auf dem Pi 400 hält der Netzdienst die Verbindung danach selbst. Haben mehrere Zugangspunkte denselben Netznamen, wählt er den mit dem stärksten Signal. Fällt der Zugangspunkt aus oder antwortet das Gateway nicht mehr, sucht er neu und verbindet wieder, zuerst nach 2 Sekunden, später höchstens alle 30 Sekunden. Das gilt auch, wenn schon die erste Anmeldung scheitert. Offene TCP-Verbindungen gehen dabei verloren.

**Wer die Profildatei lesen kann, kann das Netz benutzen.** Nicht in geteilte Images oder Sicherungen kopieren.

## Beispiele

```text
wifijoin save
wifijoin auto
ping
```

## Siehe auch

`wifiscan`, `ping`, `netstat`, `wifiprobe`
