# Stand des I/O-Managers

Englische Originalfassung: [status.md](status.md)

Stand 2026-11-27. „Emulator“ heißt geprüft durch `tests/q9ioman_68k_emutest.a` auf dem 68k-Kernel
(beide Kernelvarianten, 89 Prüfungen, gestartet mit `kernel/kernel_68k/tools/ioman_emu_test.sh`);
„Host“ heißt geprüft durch die Hosttests.

## Dienste, die der Manager vom Kernel bekommt

| Dienst | Stand | Hinweise |
|---|---|---|
| `Q$Open` | fertig | Backends und Dateimanager; Prozesspfad = erstes freies Wort; Host, Emulator |
| `Q$Create` | fertig | gleicher Weg wie Open (Create-Einsprung des Dateimanagers); Host, Emulator (RBF) |
| `Q$Read`, `Q$Write` | fertig | Host; Emulator für Read (Backend, RBF) |
| `Q$ReadLn`, `Q$WritLn` | fertig | Host; Emulator für WritLn (SCF) |
| `Q$Seek`, `Q$GetStt`, `Q$SetStt` | weitergereicht | der Manager leitet sie weiter; die Statusformate gehören zum Dateimanager; Host, Emulator (RBF: `SS_Pos`, `SS_Size` lesen und setzen) |
| `Q$Close` | fertig | gibt den Prozesspfad frei; Host, Emulator; das Prozessende schließt offene Pfade (Emulator) |
| `Q$Attach`, `Q$Detach` | fertig | Gerätetabelle, Treiber-Init/-Term, vollständige Rücknahme bei Fehlern; Host, Emulator (Testdienste) |
| `Q$Dup` | fertig | Benutzerzähler im Pfaddeskriptor; Close erst durch den letzten Benutzer; Image-Test |
| `Q$ChgDir` | fertig | der Dateimanager prüft das Verzeichnis; der Manager hält das Gerät bei `$148`/`$158` des Prozesses; Image-Test, Emulator (danach Create mit relativem Namen) |
| `Q$MakDir`, `Q$Delete` | fertig | Namenseinsprung des Dateimanagers; Emulator (RBF) |
| `Q$SGetSt` | fertig | `Q$GetStt` über eine Systempfadnummer, wie beim Referenz-Manager: nur `SS_Opt` (Besitzer oder Superuser, sonst `E$Permit`) und `SS_DevNm`, vom Manager beantwortet; der Dateimanager wird nicht gerufen, jeder andere Code ergibt `E$UnkSvc`; Host, Emulator |

`Q$Load` ist fertig: Es sucht immer im Ausführungsverzeichnis (die Shell übergibt `$80` ohne
Ausführungsbit); jedes Modul der Datei wird mit `Q$VModul` eingetragen, das erste gelinkt
(Image-Test: Programme werden aus `/dd/CMDS` geladen). `Q$GetStt` `SS_OPT` beantwortet der
Manager, bevor er den Dateimanager ruft; `SS_DEVNM` beantwortet nur der Manager und reicht es nicht
weiter (die Dateimanager kennen es nicht). Jeder Aufruf eines Dateimanagers trägt seine
Dienstnummer im oberen Wort von `R$a7` (`$3C`) des Rahmens, wo die Dateimanager sie lesen; der
Manager setzt sie für den Aufruf und stellt danach den Wert des Aufrufers wieder her (seine eigenen
Rahmen für Verzeichnisse und `Q$Load` hatten dort keine oder eine andere Nummer). Einen absoluten
Namen bekommen zuerst die Backends angeboten; kennt ihn keines, stellt der Manager `D1` und das
Statusregister des Rahmens wieder her, bevor der Dateimanager läuft (der gescheiterte Versuch hatte
seinen Fehler dort hinterlassen, und RBF nimmt die Attribute von `Q$Create` aus `D1`; gefunden durch
den Abschnitt `file` des Emulatortests).

I/O-Aufrufe aus dem Systemzustand arbeiten wie beim Referenz-Manager mit Systempfadnummern:
Neben den einfachen Einsprüngen (Prozesspfadnummern, Benutzerzustand) meldet der Manager zweite
Einsprünge `$8082`..`$808F` an (Dup, Create, Open, Seek, Read, Write, ReadLn, WritLn, GetStt,
SetStt, Close). Sie reichen die Nummer in `D0.w` unverändert weiter und rühren die Pfadtabelle
des Prozesses nie an; Open und Create liefern die Systempfadnummer, Dup gibt demselben Pfad einen
Benutzer mehr und liefert seine Nummer, Close beendet einen Benutzer. Der Kernel nimmt sie bei
einem TRAP aus dem Systemzustand (Punkt 10 in `kernel/kernel_68k/docs/KERNEL_IOMAN_CONTRACT_de.md`):
Dateimanager und Treiber, die den Manager rufen, und der Kernel beim Schließen der Pfade eines
endenden Prozesses. Geprüft durch den Abschnitt `sys` des Emulatortests (Testdienst `$78`) und
mit den eigenen zweiten Einsprüngen des Referenz-Managers durch die Login-Tests.

Systemstart: Nach `Q$SSvc` öffnet der Einsprung die Konsole des Init-Moduls als Pfade 0/1/2 und
wechselt auf das Systemgerät (Daten- und Ausführungsverzeichnis), und zwar über echte Dienstaufrufe,
damit die Dateimanager einen vom Kernel gebauten Rahmen bekommen. Fehler dabei sind nicht fatal;
das Startprogramm meldet sie. Die Testfassung lässt den Systemstart aus (der Emulatortest zählt die
Benutzer von `term` und `dd` ab null). Geprüft durch den Login-Test mit der Referenz-Bootdatei
(`kernel/kernel_68k/tools/ioman_login_test.sh`, beide Kernelvarianten): `/dd` bleibt angemeldet,
das Banner des CF-Treibers erscheint einmal statt nach jedem Kommando.

`Q$PErr` gibt „ERROR #ggg:nnn“ auf dem Fehlerpfad aus und mit Meldungsdatei die passende Zeile
samt Fortsetzungszeilen. `Q$IODel` weist ein Modul ab, das die Gerätetabelle nutzt. `Q$IOQu` führt
eine eigene Warteschlangentabelle (Wartender, Besitzer); der Besitzer weckt seine Wartenden, wenn
er einen Dienst des Managers verlässt, und ein Wartender, dessen Besitzer nicht mehr existiert,
kehrt zurück. SCF, RBF und der Pipe-Manager rufen `Q$IOQu` im Systemzustand direkt über die
Dispatch-Tabelle auf, ohne eigenen Rahmen (A5 ist noch der Rahmen des Benutzeraufrufs, den sie
bedienen): Der Einsprung nimmt den Prozess aus dem Register `D0.w`, erhält alle Register und rührt
keinen Rahmen an. Alle drei prüft `tests/q9ioman_68k_svctest.c` im Emulator.

Warten: Ein belegtes Gerät ist Sache des Dateimanagers (RBF und SCF warten mit `Q$IOQu` auf
`V_BUSY` der statischen Daten). Ein belegter Pfad ist wie beim Referenz-Manager Sache des
Managers: Vor jedem Dateimanageraufruf wartet er, solange ein anderer Prozess in einem Aufruf auf
demselben Pfad steckt (`PD_CPR`, ein über `Q$Fork`/`Q$Dup` geteilter Pfad), trägt dann den
Aufrufer ein (`PD_CPR`, `PD_LProc`) und gibt `PD_CPR` nach dem Aufruf frei; RBF verlässt sich
darauf, dass `PD_CPR` nur während eines Aufrufs gesetzt ist (Satzsperren anderer Pfade auf dieselbe
Datei). Der Abschnitt `par` des Emulatortests lässt zwei Prozesse abwechselnd eine Datei auf `/dd`
öffnen, lesen und schließen, während der andere seinen Pfad hält.

## Wie im Original beibehalten

- **Keine Sperren; der Systemzustand wird nicht verdrängt.** Die Tabellen des Managers haben wie
  beim Referenz-Manager keine eigenen Sperren. Der 68k-Kernel schaltet nicht von einem Prozess weg,
  der in einem Dienst steckt (Punkt 8 in `kernel/kernel_68k/docs/KERNEL_IOMAN_CONTRACT_de.md`); ein
  anderer Prozess kommt nur in den Manager, während der erste schläft (`Q$Sleep`, `Q$IOQu`), und
  diese Stellen sind behandelt (Belegtmarken der Pfade, I/O-Warteschlange, Wiedereintritt aus einem
  Backend).
- **Verzeichnisgeräte bleiben angemeldet.** `Q$ChgDir` gibt dem neuen Verzeichnisgerät einen
  Benutzer und behält den des alten; `Q$Fork` kopiert die Verzeichnisfelder (`$148..$167`) ohne
  eigenen Benutzer, und das Prozessende rührt sie nicht an. Ein Gerät, das einmal Verzeichnis war,
  wird deshalb nie beendet. So arbeitet das Referenzsystem: Der Referenzkernel kopiert die 32 Bytes
  beim Fork und greift sonst nicht darauf zu, und `I$ChgDir` des Referenz-I/O-Managers erhöht
  `V$USRS` des neuen Geräts (gesättigt bei `$FFFF`) und senkt das alte nie (geprüft an der
  68k-Referenz-Bootdatei). Eine genaue Zählung der Verzeichnisbenutzer bräuchte einen neuen Fork-
  und Exit-Haken zwischen Kernel und Manager; nicht geplant.

## Offene Punkte

- x86-Anbindung des Managers.
- **Zugriffsmodus bei Read und Write.** Der Referenz-Manager weist `Q$Read`/`Q$ReadLn` auf einem
  Pfad ohne Lese- oder Ausführungsrecht und `Q$Write`/`Q$WritLn` ohne Schreibrecht mit
  `E$BMode` ab, bevor der Dateimanager läuft. Dieser Manager prüft den Modus bei
  Dateimanagerpfaden noch nicht.

## Entwurfsentscheidungen für das erste Release

Das erste Release macht, was OS-9 macht; Erweiterungen und Verbesserungen kommen danach.

- **Steuerbefehle:** über `Q$SetStt` mit Statuscodes wie bei OS-9; `Q$Read`/`Q$Write` nur für
  Daten. Kein eigener Befehlskanal.
- **Asynchrone I/O:** keine, wie bei OS-9. Alle Aufrufe sind synchron; ein wartender Treiber
  legt seinen Prozess schlafen, bis der Interrupt ihn weckt. Puffer und Rahmen gehören dem
  Aufrufer und müssen gültig bleiben, bis der Aufruf zurückkehrt; der Manager behält keine Kopien.
- **Adressprüfungen:** keine, wie bei OS-9 ohne Speicherschutz. Puffer werden so benutzt, wie sie
  übergeben werden. Eine Bereichs- und Rechteprüfung gehört zu einem Kernel mit Speicherschutz.
