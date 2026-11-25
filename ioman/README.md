# Q9-IOMan

I/O-Manager des Q9-Systems (Modulname `ioman`). Er verwaltet die
Pfadtabelle, ordnet Namen über ihr Präfix einem Backend zu (`/dd/…` →
Backend für `/dd`) und reicht die Pfadoperationen an dieses Backend weiter.

| Ordner | Inhalt |
|---|---|
| `ioman_common/` | gemeinsamer Teil, vorerst leer (wird später entschieden) |
| `ioman_68k/` | Kern (Pfadtabelle, Backend-Register, Weiterleitung, Fehlerabbildung auf `QErr$…`, residente Instanz) und 68k-Anbindung: Registerrahmen lesen und schreiben, Modul-Einstieg in Assembler |
| `tests/` | Hosttests (67 Prüfungen) |

## Bauen

```sh
make test                                   # Hosttests mit dem Host-Compiler
make module Q9_SDK=/pfad/zum/Q9-SDK         # 68k-Modul build/ioman mit QCC
```

Die Modulkette ist `qcpp → qcir → qir68k → qr68k → ql68k`. Das Modul ist ein
Systemmodul (Typ 12, Attribute re-entrant und Systemzustand).

## Stand

Der IOMan ist ein Prototyp. Fertig und getestet:

- Pfadtabelle mit Öffnen, Anlegen, Operation und Schließen; Pfadnummern
  ab 1
- Backend-Register mit Präfix-Routing (längstes Präfix gewinnt, nur an
  Namensgrenzen)
- Zugriffsmodus wird vor dem Backend-Aufruf geprüft (`QErr$BMode`)
- Backends dürfen den Manager erneut aufrufen; ein aktiver oder gerade
  schließender Pfad kann nicht geschlossen werden
- 68k-Dekodierung aller Dienste von `Q$Create` bis `Q$Close` und Rückgabe
  über Carry und D1.w

Offen:

- Im 68k-Modul installiert der Einstieg bisher nur `Q$Open`, `Q$Read` und
  `Q$Close`.
- `Q$Attach`/Gerätedeskriptoren, Dateimanager- und Treiberanbindung (SCF,
  RBF) fehlen; ohne registriertes Backend endet `Q$Open` mit `QErr$MNF`.
- `Q$Dup`, Pfade beim Prozessende und `Q$ChgDir` fehlen.
- Die x86-Anbindung fehlt; der x86-Kernel benutzt bis dahin ein
  vorhandenes `ioman`-Modul.
- Ein Lauf des neuen Moduls im 68k-Kernel wird wiederholt, sobald der
  68k-Kernel hier liegt.
