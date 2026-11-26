# Stand des I/O-Managers

Englische Originalfassung: [status.md](status.md)

Stand 2026-11-26. „Emulator“ heißt geprüft durch `tests/q9ioman_68k_emutest.a` auf dem 68k-Kernel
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
| `Q$Dup` | fertig | Benutzerzähler im Pfaddeskriptor; Close erst durch den letzten Benutzer; Image-Test |
| `Q$ChgDir` | fertig | der Dateimanager prüft das Verzeichnis; der Manager hält das Gerät bei `$148`/`$158` des Prozesses; Image-Test |
| `Q$MakDir`, `Q$Delete` | fertig | Namenseinsprung des Dateimanagers; noch in keinem Test |
| `Q$SGetSt` | offen | systemweiter Status; Zweck und Vertrag noch festzulegen |

`Q$Load` ist fertig: Jedes Modul der Datei wird mit `Q$VModul` eingetragen, das erste gelinkt
(Image-Test: Programme werden aus `/dd/CMDS` geladen). `Q$GetStt` `SS_OPT` und `SS_DEVNM`
beantwortet der Manager, bevor er den Dateimanager ruft. Beim Start öffnet der Manager die Konsole
des Init-Moduls als Pfade 0/1/2 und wechselt auf das Systemgerät (Daten) und dessen `CMDS`
(Ausführung). `Q$PErr` gibt „ERROR #ggg:nnn“ auf dem Fehlerpfad aus und mit Meldungsdatei die
passende Zeile samt Fortsetzungszeilen. `Q$IOQu` führt eine eigene Warteschlangentabelle (Wartender,
Besitzer); der Besitzer weckt seine Wartenden, wenn er einen Dienst des Managers verlässt. `Q$IODel`
weist ein Modul ab, das die Gerätetabelle nutzt. Alle drei prüft `tests/q9ioman_68k_svctest.c` im
Emulator (das echte Warten von `Q$IOQu` nur über die Image-Tests).

## Offene Punkte

- Ein Prozess bekommt bei `Q$Fork` Kopien der Verzeichnisfelder ohne eigenen Gerätebenutzer;
  `Q$ChgDir` behält deshalb den Benutzer des alten Verzeichnisses (Geräte werden dadurch nie beendet).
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
