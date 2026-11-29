# Benutzerzustand für Programme (Plan)

Englische Originalfassung: [USER_STATE_PLAN.md](USER_STATE_PLAN.md)

Stand 2026-11-28.

## Warum

OS-9/68k lässt Programme im Benutzermodus laufen (Supervisor-Bit gelöscht) und Dienste im
Systemzustand (Supervisor-Modus, auf einem Systemstack des Prozesses). Der 68k-Kernel hier startet
jeden Prozess mit SR = `$2000` (Supervisor). Das stammt vom ersten Scheduler (August 2026): Die
beiden Testprozesse waren Kernelroutinen, und jeder spätere Prozess hat denselben Startrahmen
behalten. Dienste laufen auf dem Stack des aufrufenden Programms (der Kernel gibt dafür jedem
Programmblock 4 KB dazu).

Folgen:

- Programme dürfen privilegierte Befehle ausführen (SR ändern, Interrupts sperren); unter OS-9
  lösen sie eine Privilegverletzung aus.
- Der Systemzustand ist nicht an der CPU ablesbar. Der Trap-Pfad nimmt einen Ersatz (der Aufrufer
  ist selbst ein Dienst: verschachtelter Kernel-Handler oder Verdrängungszähler `$3AC` > 0), siehe
  Punkt 10 in [KERNEL_IOMAN_CONTRACT_de.md](KERNEL_IOMAN_CONTRACT_de.md).
- Ein Programm sieht S = 1 in seinem Statusregister.

## Wie der Referenzkernel es macht

Geprüft an der Disassemblierung des Referenzkernels (`Q9-OS-ghidra/full_dump.tsv`):

- Der Systemstack eines Prozesses liegt am Ende seines Prozessdeskriptors. `D_ProcSz` (`$3E2`)
  = fester Teil + Systemstackgröße, aufgerundet auf die Speicherblockgröße; die Stackgröße kommt
  aus dem Init-Modul (Wort `$7E`, `$5DC` = 1500 Byte im Referenz-Init), mit einem Mindestwert.
- `P$sp` (`$08`) ist der gesicherte Systemstackzeiger, `P$usp` (`$0C`) der gesicherte
  Benutzerstackzeiger. Der Trap-Ausgang sichert beide (`move.l SP,8(A4)`, `move USP,A0`,
  `move.l A0,$C(A4)`).
- Wort `$3B0` des Deskriptors = Offset des Stackendes, `$3B2` = Stackgröße; ein Wächter-Langwort
  `"Jimi"` (`$4A696D69`) an der niedrigsten Stackadresse wird auf dem Weg zurück in den
  Benutzerzustand geprüft.
- Das Registerabbild eines Prozesses liegt mit 72 Byte oben auf seinem Systemstack.

## Schritte

Jeder Schritt endet mit der vollen Kernel-Regression (21 Stufen), den Hosttests und dem
Emulatortest des I/O-Managers und wird einzeln gemergt.

1. **Systemstack im Deskriptor.** Die Deskriptorgröße wächst von `$400` auf `$2000` (Felder
   bleiben in `$000`..`$3FF`, Systemstack `$400`..`$1FFF`); eine Definition in `q9m68k_config.h`
   statt vier. Wächter-Langwort `"Jimi"` bei `$400`. `D_ProcSz` meldet die neue Größe. `P$usp`
   (`$0C`) ist reserviert. Keine Verhaltensänderung.
2. **Programme im Benutzermodus.** Startrahmen (Fork, Chain, Intercept) kommen auf den Systemstack
   mit SR = `$0000`; `P$usp` = Programmstack. Jeder Umschaltweg (Timer, Sleep, Wait, Exit,
   Signalzustellung, Debugger) sichert und lädt USP. Dienste, die den Stack des Aufrufers lesen,
   nehmen USP statt A7 (`R$a7`). Die Rahmenprüfung akzeptiert Benutzermodus-Rahmen.
   Kernelinterne Prozesse (Idle) bleiben im Supervisor-Modus.
3. **Aufräumen.** Systemzustand = Supervisor-Bit des Aufrufers (wie OS-9); der Ersatz aus Punkt 10
   entfällt. Die 4-KB-Dienstreserve in Programmblöcken entfällt. Eine Privilegverletzung in einem
   Programm wird wie jede andere Programm-Exception behandelt (`Q$STrap`-Handler oder Prozessende
   mit dem Fehler). Den echten Systemstackverbrauch messen (Hochwassermarke im
   Entwicklungskernel) und die Stackgröße wie beim Referenzkernel aus dem Init-Modul nehmen, mit
   einem Mindestwert, den der C-Kernel braucht.

## Stand

| Schritt | Stand |
|---|---|
| 1 | fertig (PR #55) |
| 2 | fertig: Programme laufen im Benutzermodus (Emulatortest-Abschnitt `user`, PR #56) |
| 3 | fertig (Stackgröße aus dem Init-Modul: siehe unten) |

Schritt 2 im Einzelnen: `Q9M_ProcFork` baut den Startrahmen oben auf dem Systemstack mit
SR = `$0000` und setzt `P$usp`; `Q$Chain` baut ihn im neuen Block, und `Q9M_SysFChain` kopiert ihn
am Ende nach oben auf den Systemstack. Jede Stelle, die einen Prozess verlässt, sichert USP
(`Q9M_UspSave`), jede, die einen betritt, lädt ihn (`Q9M_ResumeTrapFlag`). Das Intercept-Link wächst
um den Benutzerstackzeiger des Hauptprogramms (Abstand 76 Byte), den `Q$RTE` wiederherstellt. Der
Debugger meldet A7 eines Programms im Benutzermodus aus `P$usp`. Die Rahmenprüfung im Timer
akzeptiert einen Benutzermodus-Rahmen im Systemstack.

Schritt 3 im Einzelnen: Eine Exception in einem Programm ohne eigenen Handler beendet den Prozess
mit dem Exit-Status 100 + Vektornummer über den Exit-Stub (`Q9M_ExcTrap`; der Referenzkernel macht
es genauso mit `addi.w #$64`); ein Fehler im Supervisor-Modus hält weiter mit der Diagnose an. Ein
TRAP aus dem Benutzermodus ist am Supervisor-Bit als Benutzerzustand erkannt; der Ersatz aus Punkt
10 des Vertrags bleibt nur für Aufrufer im Supervisor-Modus (Dienste sowie Kernelprozesse auf
oberster Ebene, die wie Programme als Benutzerzustand gelten). Fork und Chain geben dem
Programmblock die 4-KB-Dienstreserve nicht mehr dazu. Der Entwicklungskernel prüft beim Freigeben
eines Deskriptors das Wächter-Langwort und hält mit der Trace-Operation `$30` an, wenn es zerstört
ist.

Stackgröße aus dem Init-Modul, wie beim Referenzkernel: `D_ProcSz` = `$400` + Systemstackgröße
(Init-Wort `$7E`), aufgerundet auf 16 Byte, abgelegt bei `$3E2`; jeder Benutzer (Prozess-Pool,
Startrahmen, Rahmenprüfung im Timer, `Q$Chain`) liest sie dort. Eine Stackgröße unter 1500 Byte
(`$5DC`, der Mindestwert des Referenzkernels) wird mit der Warnung des Referenzkernels durch den
Mindestwert ersetzt („kernel: Warning - proc desc stack size [Init] too small, ignored“); ein
Init-Modul, das für `$7E` zu kurz ist, bekommt den Mindestwert ohne Meldung. Der C-Kernel gibt
eine feste Reserve von `$600` Byte dazu, mit dem Referenz-Init ist der Deskriptor also `$FE0` Byte
groß (Stack 3036 Byte; vorher `$2000`).

Messung (2026-11-28, Entwicklungskernel, ganze Regression): Der Systemstack wurde beim Belegen des
Deskriptors mit einem Muster gefüllt und beim Freigeben durchsucht (2056 Prozessenden). Die meisten
Prozesse brauchten 500 bis 770 Byte; am meisten waren es `$578` = 1400 Byte, im Emulatortest des
eigenen I/O-Managers (seine Dienste sind übersetztes C). Das liegt nahe an den 1500 Byte des
Referenz-Init und deckt Wege nicht ab, die die Regression nicht erreicht (verschachtelte
Interrupts, tiefe Dateimanager-Aufrufe), daher die Reserve. Der Messcode war vorübergehend und ist
nicht Teil des Kernels.
