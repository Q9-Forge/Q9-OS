# netstat

Zeigt die Netzadresse oder die Netzzähler.

## Aufruf

```text
netstat [-i|-s]
```

## Optionen

| Option | Beschreibung |
|--------|--------------|
| *(keine)*, `-s` | Zeigt die Zähler für empfangene und gesendete Rahmen, verworfene Rahmen und TCP-Wiederholungen. |
| `-i` | Zeigt IPv4-Adresse, Netzmaske und Gateway oder `Not connected`. |
| `-?` | Zeigt die Aufrufsyntax. |

## Beispiele

```text
netstat -i
IPv4 192.168.100.128
Mask 255.255.0.0
Gateway 192.168.0.1
netstat
Frames RX 1520 TX 873 drops 0 retransmits 2
```

## Siehe auch

`ping`, `wifijoin`
