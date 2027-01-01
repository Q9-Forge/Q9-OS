# ping

Prüft, ob das Gateway oder ein Rechner antwortet.

## Aufruf

```text
ping [-c anzahl] [rechner]
```

## Optionen

| Option | Beschreibung |
|--------|--------------|
| *(keine)* | Sendet vier Echo-Anfragen an das Gateway. |
| `rechner` | Rechnername oder IPv4-Adresse in Punktschreibweise als Ziel. |
| `-c anzahl` | Zahl der Anfragen, 1 bis 9999. |
| `-?` | Zeigt die Aufrufsyntax. |

## Beschreibung

`ping` sendet jede Sekunde eine ICMP-Echo-Anfrage und zeigt jede Antwort mit ihrer Laufzeit. Ein Rechnername wird vorher per DNS aufgelöst.

```text
PING example.com (192.0.2.7): 8 data bytes
16 bytes from 192.0.2.7: icmp_seq=1 ttl=57 time=14 ms
Request timeout for icmp_seq=2
16 bytes from 192.0.2.7: icmp_seq=3 ttl=57 time=12 ms
16 bytes from 192.0.2.7: icmp_seq=4 ttl=57 time=13 ms

--- 192.0.2.7 ping statistics ---
4 packets transmitted, 3 received, 25% packet loss
round-trip min/avg/max = 12/13/14 ms
```

`Request timeout` heißt: Auf diese Anfrage kam keine Antwort. Verlorene Anfragen werden nicht heimlich wiederholt. `Network unavailable` heißt: Q9 selbst hat gerade keine Netzverbindung. Kommt gar keine Antwort, endet der Befehl mit Fehler.

Q9 beantwortet auch Echo-Anfragen anderer Rechner.

## Beispiele

```text
ping
ping 192.168.123.250
ping -c 20 example.com
```

## Siehe auch

`wifijoin`, `wifiscan`, `netstat`, `dnslookup`, `tcpcheck`
