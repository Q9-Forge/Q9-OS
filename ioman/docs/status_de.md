# Stand des I/O-Managers

Englische Originalfassung: [status.md](status.md)

Stand 2026-11-25. „Emulator“ heißt geprüft durch `tests/q9ioman_68k_emutest.a` auf dem 68k-Kernel
(beide Kernelvarianten, 59 Prüfungen, gestartet mit `kernel/kernel_68k/tools/ioman_emu_test.sh`);
„Host“ heißt geprüft durch die Hosttests.

## Dienste, die der Manager vom Kernel bekommt

| Dienst | Stand | Hinweise |
|---|---|---|
| `Q$Open` | fertig | Backends und Dateimanager; Prozesspfad = erstes freies Wort; Host, Emulator |
| `Q$Create` | fertig | gleicher Weg wie Open (Create-Einsprung des Dateimanagers); Host, nicht im Emulatortest |
| `Q$Read`, `Q$Write` | fertig | Host; Emulator für Read (Backend, RBF) |
| `Q$ReadLn`, `Q$WritLn` | fertig | Host; Emulator für WritLn (SCF) |
| `Q$Seek`, `Q$GetStt`, `Q$SetStt` | weitergereicht | der Manager leitet sie weiter; die Statusformate gehören zum Dateimanager; Host, nicht im Emulatortest |
| `Q$Close` | fertig | gibt den Prozesspfad frei; Host, Emulator; das Prozessende schließt offene Pfade (Emulator) |
| `Q$Attach`, `Q$Detach` | fertig | Gerätetabelle, Treiber-Init/-Term, vollständige Rücknahme bei Fehlern; Host, Emulator (Testdienste) |
| `Q$Dup` | offen | bearbeitet der Kernel, der Manager erfährt nichts davon; braucht einen Benutzerzähler je Pfad |
| `Q$ChgDir` | offen | bearbeitet der Kernel (speichert den Namen); noch kein Dateimanageraufruf |
| `Q$MakDir`, `Q$Delete` | offen | dekodiert und an ein Backend geleitet (Host); nicht als Einsprünge installiert, kein Dateimanageraufruf |
| `Q$SGetSt` | offen | systemweiter Status; Zweck und Vertrag noch festzulegen |

Weitere Dienste, die ein vollständiges System von der I/O-Seite braucht: `Q$Load` (Modul über das
Dateisystem laden), `Q$PErr` (Fehlertext ausgeben), `Q$IOQu`/`Q$IODel` (I/O-Warteschlange). Keiner
davon ist im Manager. Ob Kernel oder Manager sie bereitstellt, ist noch offen.

## Offene Punkte

- Relative Pfadnamen und die Arbeitsverzeichnisse eines Prozesses (braucht `Q$ChgDir`).
- `Q$Dup`: Benutzerzähler je Pfad, Close erst durch den letzten Benutzer.
- Größe der Gerätetabelle aus dem Init-Modul statt fester 16 Einträge.
- Sperren: Die Tabellen sind nicht gegen Verdrängung geschützt. Aufrufe müssen serialisiert bleiben,
  bis der Kernel eine Sperre anbietet; verschachtelte Aufrufe aus einem Backend (Wiedereintritt) sind
  schon behandelt.
- Warten auf ein belegtes Gerät oder einen belegten Pfad (Wecken über die Felder +4..+8 des
  statischen Speichers).
- x86-Anbindung des Managers.

## Entwurfsfragen

- **Steuerbefehle:** über `Q$SetStt` mit eigenen Statuscodes oder über einen eigenen Befehlskanal?
  Derzeitige Neigung: `Q$SetStt` für Steuerung, `Q$Read`/`Q$Write` nur für Daten.
- **Asynchrone I/O:** Alle Aufrufe sind synchron. Puffer und Rahmen gehören dem Aufrufer und müssen
  gültig bleiben, bis der Aufruf zurückkehrt; der Manager behält keine Kopien. Asynchrone Aufrufe
  bräuchten eine eigene Lebensdauer der Anforderung, Abschlussmeldung und Abbruch.
- **Adressprüfungen:** Puffer werden als Adressen übergeben. Eine echte Bereichs- und Rechteprüfung
  braucht Speicherschutz im Kernel.
