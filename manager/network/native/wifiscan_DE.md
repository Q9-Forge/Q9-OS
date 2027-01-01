# wifiscan

Zeigt die WLAN-Netze in Reichweite, das stärkste zuerst.

## Aufruf

```text
wifiscan
```

## Optionen

| Option | Beschreibung |
|--------|--------------|
| `-?` | Zeigt die Aufrufsyntax. |

## Beschreibung

`wifiscan` sucht einige Sekunden lang auf allen erlaubten Kanälen und zeigt jeden gefundenen Zugangspunkt. Eine bestehende WLAN-Verbindung bleibt dabei erhalten, Antworten können in dieser Zeit etwas später kommen.

```text
  Signal   Channel  Access point       Security       Name
* -47 dBm        6  02:00:5e:10:00:01  WPA2           Beispielnetz
  -71 dBm       36  02:00:5e:10:00:02  WPA2/WPA3      Beispielnetz
  -88 dBm       11  02:00:5e:10:00:03  WPA2           (hidden)
3 access points, * = connected
```

| Spalte | Bedeutung |
|--------|-----------|
| `*` | Mit diesem Zugangspunkt ist Q9 verbunden. |
| `Signal` | Empfangsstärke. Näher an 0 ist besser: bis -60 gut, unter -75 schwach, unter -85 kaum brauchbar. |
| `Channel` | Kanal: 1 bis 13 im 2,4-GHz-Band, ab 36 im 5-GHz-Band. |
| `Access point` | Hardware-Adresse. So lassen sich mehrere Zugangspunkte mit gleichem Namen unterscheiden. |
| `Security` | Verschlüsselung. `open` ist unverschlüsselt, `login` verlangt eine Anmeldung am Server. Q9 kann sich mit WPA2 verbinden. |
| `Name` | Netzname. `(hidden)` steht für Netze, die ihren Namen nicht aussenden. |

Die Suche hört nur zu und sendet nichts. Ein einzelner Durchlauf kann deshalb ein schwaches Netz übersehen; dann hilft ein zweiter Aufruf. Ist das Funkmodul noch aus, startet `wifiscan` es mit den Dateien aus `/dd/SYS/WIFI`; das darf nur der Superuser. Verbindet sich Q9 gerade mit einem Netz, wartet der Befehl.

## Beispiele

```text
wifiscan
```

## Siehe auch

`wifijoin`, `ping`, `netstat`
