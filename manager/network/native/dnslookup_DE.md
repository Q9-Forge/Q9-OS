# dnslookup

Prüft, ob sich ein Rechnername auflösen lässt.

## Aufruf

```text
dnslookup rechnername
```

## Optionen

| Option | Beschreibung |
|--------|--------------|
| `-?` | Zeigt die Aufrufsyntax. |

## Beschreibung

`dnslookup` fragt den per DHCP erhaltenen DNS-Server nach der Adresse von `rechnername`. Ausgegeben wird `DNS lookup succeeded` oder `Host lookup failed`; die Adresse selbst wird nicht angezeigt.

## Beispiele

```text
dnslookup example.com
```

## Siehe auch

`ping`, `tcpcheck`
