# tcpcheck

Prüft eine TCP-Verbindung zu einem Webserver.

## Aufruf

```text
tcpcheck rechner
```

## Optionen

| Option | Beschreibung |
|--------|--------------|
| `-?` | Zeigt die Aufrufsyntax. |

## Beschreibung

`tcpcheck` löst `rechner` auf, verbindet sich mit Port 80, sendet eine HTTP-`HEAD`-Anfrage und prüft den Anfang der Antwortzeile. Eine Antwort zeigt, dass TCP in beide Richtungen funktioniert, auch wenn der Server die Anfrage ablehnt. Ausgegeben wird `TCP HTTP reply verified` oder `TCP check failed`. Die Prüfung nutzt unverschlüsseltes HTTP und sendet keine Zugangsdaten.

## Beispiele

```text
tcpcheck example.com
```

## Siehe auch

`ping`, `dnslookup`
