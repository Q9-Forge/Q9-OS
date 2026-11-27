# Aufruf- und Rückgabevertrag Kernel ↔ I/O-Manager

Englische Originalfassung: [KERNEL_IOMAN_CONTRACT.md](KERNEL_IOMAN_CONTRACT.md)

Dieses Dokument beschreibt den Vertrag, wie ihn `q9m68k_entry.a` umsetzt (`Q9M_TrapCallExternal`,
`Q9M_TrapExtInvoke`, `Q9M_TrapTryManagerPathIO`, `Q9M_TrapManagerPathBookkeeping`). Ein I/O-Manager
(und jeder per `Q$SSvc` installierte externe Dienst) muss genau diesen Vertrag erfüllen.
`tools/ioman_contract_check.sh` prüft, dass die tragenden Anweisungen noch im Quelltext stehen.

## 1. Welche Aufrufe gehen an den I/O-Manager

| Auslöser | Ziel |
|---|---|
| Callcode per `Q$SSvc` extern registriert (`Q9M_SSvcExternalBase[Callcode] != 0`) | der registrierte Handler |
| `Q$Dup` (`$82`) und `$88..$8F` (Seek, Read, Write, ReadLn, WritLn, GetStt, SetStt, Close) | die Routine aus `Q9M_MgrRoutineTable`, **nur** wenn der Pfad dem Manager gehört (Bit 15 im Pfadtabellenwort) und der Pfadindex < 32 ist; sonst der native Handler |
| `Q$Open` (`$84`) | `Q9M_IOpenManagerRoutine`, außer der Name ist genau `/term` und die Konsole läuft nicht über den Manager (`Q9M_ConsoleViaIOMan = 0`); dann der native Handler |
| `Q$Create` (`$83`) | wie `Q$Open`, soweit extern registriert |

Ein Pfad des Managers trägt Bit 15 in seinem Pfadtabellenwort. Der Kernel löscht das Bit für die Dauer
des Aufrufs (der Manager erwartet die rohe Pfaddeskriptornummer) und setzt es danach wieder
(`Q9M_TrapManagerPathBookkeeping`).

## 2. Eingabe an den Handler

| Register | Inhalt |
|---|---|
| `A5` | Basis des 72-Byte-Registerrahmens `R$` (`D0-D7/A0-A6` aufsteigend, danach `R$a7`, `R$sr`, `R$pc`, `R$fmt`) |
| `R$a7` hohes Wort (`$3C(A5)`) | Callcode (nicht der Stackzeiger) |
| `R$a7` niedriges Wort (`$3E(A5)`) | `D0.w` des Aufrufers (Pfadindex), für die Nachbuchung |
| `A0` | ursprüngliches `A0` des Aufrufers (z. B. der Pfadname), aus `$20(A5)` |
| `A3` | Static-Zeiger des Dienstes aus der zweiten Hälfte der Dispatch-Tabelle (`USRDIS + $400 + 4*Callcode`), wie von `Q$SSvc` abgelegt |
| `A4` | Prozessdeskriptor des aufrufenden Prozesses |
| `A6` | **0** (= Basis der Systemglobals, der Manager adressiert sie A6-relativ); das echte `A6` des Aufrufers steht im Rahmen |
| übrige | wie beim Aufrufer (`D0`, `D1`, `A1`, `A2`, …) |

Zustand: Der Handler darf Interrupts wieder freigeben (Treiber müssen das tun). `Q9M_InTrapPath` ist
für die Dauer gelöscht (ein Dienstaufruf des Fremdcodes läuft über das PEA+RTS-Trampolin ohne
Exception-Rahmen). Die Verschachtelungstiefe `$3AC(A4)` ist beim Eintritt um 1 erhöht und danach um 1
vermindert (die Dateimanager verlassen sich auf Tiefe ≥ 1).

## 3. Rückgabe

- **Carry gesetzt = Fehler**, Fehlercode im Register `D1.w` (nicht im Rahmen). Carry gelöscht =
  Erfolg. Der Kernel sichert das CCR des Handlers sofort auf seinem eigenen Stack; zwischen Rückkehr
  und `RTE` darf nichts das Carry zerstören.
- `D1` bleibt der Registerwert des Handlers und wird **nicht** aus dem Rahmen übernommen.
- Alle übrigen Register werden aus dem Rahmen zurückgeschrieben: **der Handler legt seine Ergebnisse
  im Rahmen ab** (`D0-D7`, `A0-A6` ab `A5`).
- Der Rückweg läuft mit gesperrten Interrupts (`ori #$0700,sr`); danach gilt das SR im
  Exception-Rahmen.
- Nachbuchung nach der Rückkehr: erfolgreiches `Q$Open`/`Q$Create` → der neue Pfad (unteres Wort von
  `R$d0`) wird als Managerpfad markiert; `Q$Dup` → das Original wird wieder markiert, bei Erfolg auch
  der neue Pfad; `$88..$8F` → das Original wird wieder markiert (nach einem Close ist der Eintrag 0).

## 4. Mitbenutzer

`Q$Fork` kopiert Managerpfade, ohne den Zähler des Managers zu erhöhen. Der Kernel führt deshalb je
Pfaddeskriptor einen Überschusszähler `Q9M_MgrRefs` (`refs = Pfadtabelleneinträge − Zählung des
Managers`). `Q$Close` bei `refs > 0` zählt nur herunter und gelingt, ohne den Manager zu rufen; erst
der letzte Mitbenutzer schließt wirklich. Beim Prozessende (`Q$Exit`) wird je Managerpfad ein
gewöhnliches `Q$Close` abgesetzt.

## 5. Folgerungen für einen I/O-Manager

1. Erfolg/Fehler nur über Carry + `D1.w`; Ergebnisse im `R$`-Rahmen.
2. Den Callcode aus dem hohen Wort von `R$a7` lesen, nicht aus einem Register.
3. `A6 = 0` voraussetzen; den eigenen statischen Speicher über `A3` (Dienst-Static) erreichen.
4. Nicht erwarten, dass `A4` erhalten bleibt: der Kernel setzt es nach dem Aufruf neu.
5. C-Funktionen ruft der Kernel mit `Q9M_FARCALL` (registerneutral; einen `bsr` auf eine C-Funktion
   weist `build.sh` ab). Ein in C geschriebener Manager wird über eine Einsprungtabelle mit einer
   Registerschnittstelle wie bei einem Treiber angebunden (A1, A2, D0, D2 → Carry/D1.w).
6. Dienste, die Systemcode direkt über die System-Dispatch-Tabelle aufruft (`pea`, `move.l
   code*4(a3),-(sp)`, `rts`), bekommen keinen eigenen Rahmen: A5 ist, was der Aufrufer gerade hat,
   meist der Rahmen des Benutzeraufrufs, den er bedient. Die Referenz-Dateimanager SCF, RBF und der
   Pipe-Manager tun das mit `Q$IOQu` ($2B); ein solcher Dienst nimmt seine Eingaben aus den
   Registern, darf keinen Rahmen schreiben und erhält alle Register. (Ihre übrigen Aufrufe des
   Managers, `Q$Attach`, `Q$Detach`, `Q$Write`, `Q$WritLn`, laufen über den TRAP.)
7. Speicher aus `Q$SRqMem`/`Q$SRqCMem`, den der Manager, ein Dateimanager oder ein Treiber anfordert,
   gehört dem System, nicht dem gerade aktuellen Prozess: Nur ein TRAP aus dem Benutzerzustand macht
   den aktuellen Prozess zum Besitzer (Rückgabe bei seinem `Q$Exit`). Statische Gerätedaten,
   Pfaddeskriptoren und Puffer überleben deshalb den Prozess, während dessen Aufruf sie angefordert
   wurden.
8. Der Systemzustand wird wie bei OS-9 nicht verdrängt: Solange ein Prozess in einem externen
   Dienst steckt (Verdrängungszähler `$3AC` des Prozessdeskriptors > 0; der Trap-Pfad erhöht ihn um
   den Handler, die Dateimanager um Treiberaufrufe), schaltet der Timer nicht von ihm weg und
   `Q$AProc` schaltet nicht sofort um; die Umschaltung folgt beim ersten Tick nach dem Dienst. Der
   Manager, die Dateimanager und die Treiber brauchen deshalb keine eigenen Sperren; sie geben die
   CPU nur durch Schlafen (`Q$Sleep`, `Q$IOQu`) oder durch das Ende des Dienstes ab.
9. `Q$SGetSt` ($92) bekommt in `D0.w` eine Systempfadnummer, keinen Prozesspfad. Hat der Manager
   den Dienst angemeldet, gibt der Trap-Pfad jeden Aufruf an ihn weiter, ohne die Pfadtabelle des
   Prozesses anzusehen; der eigene Handler des Kernels gilt nur, solange kein Manager ihn anmeldet.
10. Systemzustand. Wie bei OS-9 ist ein TRAP aus dem Benutzermodus (Supervisor-Bit gelöscht;
    jedes Programm läuft im Benutzermodus, docs/USER_STATE_PLAN_de.md) Benutzerzustand. Ein TRAP
    aus dem Supervisor-Modus gilt als Aufruf aus dem Systemzustand, wenn der Aufrufer selbst ein
    Dienst ist: ein eigener Kernel-Handler (verschachtelter TRAP) oder ein externer
    (Verdrängungszähler `$3AC` > 0); Kernelprozesse auf oberster Ebene (Idle, eingebaute
    Testprozesse, der Start des I/O-Managers) gelten als Benutzerzustand. Ein solcher TRAP läuft über die System-Dispatch-Tabelle
    (Datenzeiger aus ihrer zweiten Hälfte). Seine I/O-Dienste tragen Systempfadnummern: Der Kernel
    ruft die Systemzustand-Routine des Managers (den `$80xx`-Eintrag der `Q$SSvc`-Tabelle, sonst den
    einfachen), sieht die Pfadtabelle des Prozesses nicht an und markiert nichts. Ein `Q$Close`
    auf einen Deskriptor mit zusätzlichen Benutzern aus `Q$Fork` zählt nur herunter, wie beim
    Prozesspfad. Beim Prozessende schließt der Kernel jeden Managerpfad so über seine
    Systempfadnummer und löscht das Wort der Prozesspfadtabelle selbst.

## 6. Prüfung gegen den erzeugten 68k-Code

Der Vertrag wird im Emulator gegen den echten Kernelcode geprüft, nicht nur im Quelltext: Das
Erweiterungsmodul `tests/modules/os9p2.a` installiert beim Kaltstart per `Q$SSvc` den Testhandler
`$73`, und `tests/modules/iomvtest.a` (Login-Test, Block 20, beide Kernelvarianten) ruft ihn über den
gewöhnlichen `trap #0`-Weg, also über `Q9M_TrapCallExternal`/`Q9M_TrapExtInvoke`.

| Vertragspunkt | geprüft durch |
|---|---|
| `A6 = 0`, `A4` = aktueller Prozess, `A3` = Dienst-Static, `A0` aus `R$a0`, Tiefe `$3AC(A4) ≥ 1`, `D1` = Aufrufer-`D1` | Bitmaske des Handlers, Ausgabe `vt in=FF` |
| `R$a7` hohes Wort = Callcode, niedriges Wort = Aufrufer-`D0.w` | Bits 2 und 3 derselben Maske |
| Erfolg = Carry gelöscht; `D1` ist der **Registerwert** des Handlers, nicht `R$d1` | `vt ok cc=00`, `vt d1=11` (Handler: Register `$1111`, Rahmen `$2222`) |
| Ergebnisse im Rahmen werden zurückgeschrieben | `vt a1=01` (`R$a1 = $A1A1A1A1`) |
| übrige Register bleiben | `vt keep=01` (`D3`, `D7`, `A2`) |
| Fehler = Carry gesetzt, Code in `D1.w` | `vt err cc=01`, `vt err d1=E7` |

`tests/modules/uaccttest.a` (Block 19) und `tests/modules/p2test.a` (Block 13) prüfen denselben Weg
für einen Dienst, den der Kernel selbst verschachtelt aufruft (`Q$UAcct`), und für den statischen
Speicher über `A3`. Den eigenen I/O-Manager dieses Repositorys prüft `tools/ioman_emu_test.sh`.

## 7. Offen

- Der C-Compiler hat noch keine Registerschnittstelle für ein Managermodul; das betrifft erst einen
  I/O-Manager, dessen Einsprünge in C geschrieben sind.
