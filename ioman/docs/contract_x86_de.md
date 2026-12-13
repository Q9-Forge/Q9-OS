# Vertrag Kernel ↔ IOMan ↔ Dateimanager (x86) – Entwurf

Dieses Dokument legt fest, wie der x86-Kernel, der I/O-Manager (IOMan) und
die Dateimanager zusammenarbeiten. Es ist die Grundlage für
`ioman/paramblock/` mit x86-Einstieg in `ioman/paramblock/`. **Stand: Entwurf zur gemeinsamen Durchsicht.**

English version: [contract_x86.md](contract_x86.md)

Jeder Punkt hat einen Status:

- **fest** – im x86-Kernel schon so umgesetzt oder durch die Schnittstelle
  vorgegeben, mit Beleg
- **offen** – muss noch geklärt werden, bevor der IOMan darauf aufbaut

Die Datenstrukturen stehen in `include/q9io_32.h`,
`include/q9module_32.h` und `include/q9fman_32.h`.

## 1. Start des IOMan

| Punkt | Festlegung | Status |
|---|---|---|
| Modul | Systemmodul (Typ `Q9_MT_SYSTEM`, Attribut `Q9_MA_SUPER`), Name aus dem Init-Modul (Feld bei `0x30`) | fest (`q9k_initmod.c`, `q9k_main.c`) |
| Aufruf | Der Kernel startet den IOMan wie jedes Systemmodul: EAX = Systemglobale, EBX = statischer Speicher (auch auf dem Stapel); Rückgabe in EAX, 0 = gestartet | fest (`Q9X_NativeModuleEntry`) |
| Zeitpunkt | nach `preio` und den Erweiterungsmodulen, vor dem ersten Prozess | fest (`q9k_main.c`) |
| Startpfade | Beim Start öffnet der IOMan für den Systemprozess die Konsole des Init-Moduls (Feld `+0x20`) als Pfade 0, 1 und 2 (ein Pfad, drei Abbilder) und macht das Systemgerät (Feld `+0x1C`) zu seinem Daten- und Ausführungsverzeichnis; der erste Prozess erbt beides über `Q$IOFork`. Fehlt ein Gerät, bleibt es weg | fest (Trace des vorhandenen IOMan beim Start; `pd` und `pd -x` zeigen danach `/hc1`) |
| Pfadtabelle | Zahl der Einträge aus dem Init-Modul (u16 bei `0x3E`) | fest (`q9k_initmod.c`) |

## 2. I/O-Dienste

| Punkt | Festlegung | Status |
|---|---|---|
| Nummern | `Q$AllPD` 128 … `Q$WritLn` 165 (Bereich ab 128) | fest (x86-Schnittstelle) |
| Installation | Der IOMan installiert seine Dienste beim Start mit `Q$SSvc` in die Tabellen für Benutzer- und Systemzustand | fest (`Q$SSvc` im Kernel) |
| Aufruf einer Dienstroutine | EAX = Parameterblock, EBX = Datenzeiger der Routine, auf dem Stapel Prozessdeskriptor und Registerrahmen des Aufrufers; Rückgabe: Fehlernummer in EAX; alle Register außer ESP und EBP dürfen sich ändern | fest (`Q9X_NativeService`) |
| Ohne IOMan | I/O-Dienste liefern `QErr$UnkSvc` (0xD0) | fest (Testmodul `q9io`) |
| Dienst-Tabellen | Der IOMan meldet zwei Tabellen an: die 16 Pfaddienste (`Q$Attach` 150 … `Q$WritLn` 165) in beiden; nur Benutzerzustand: `Q$CIOProc` (141); nur Systemzustand: `Q$GetPD` (129), `Q$IODel` (130), `Q$IOFork`, `Q$IOExit`, `Q$GIOProc` (140), `Q$TranPN` (142); in beiden: `Q$SGetSt` (145), `Q$GetDL` (147), `Q$Alias` (144), `Q$RdAlst` (146), `Q$Config` (166). Ein Dienst, der in der Tabelle des Aufrufers fehlt, liefert `QErr$UnkSvc`. Blockedition 1, nur `Q$Dup` auch 2; eine andere Edition weist der Kernel mit `QErr$Param` (0xE1) ab | fest (Tabellen im vorhandenen IOMan bei 0x3D14: 22 Sätze für den Benutzer-, 27 für den Systemzustand; `q9iosv`) |
| Aliasliste | `Q$Alias` (144) und `Q$RdAlst` (146), in beiden Tabellen. Die Liste gilt systemweit und liegt im Systemspeicher. Ein Alias steht für das erste Element eines absoluten Namens (`/xx/datei` mit `/xx` für `/t1` wird `/t1/datei`); aufgelöst wird bei `Q$Open`, `Q$Create`, `Q$ChgDir`, `Q$MakDir`, `Q$Delete` und `Q$Attach`, ohne Rücksicht auf Groß-/Kleinschreibung, auch Aliase von Aliasen. `Q$Alias` hängt einen neuen Alias hinten an, ersetzt das Ziel eines vorhandenen an seiner Stelle und löscht ihn bei Ziel 0 (unbekannter Alias: `QErr$BPNam`). `Q$RdAlst` schreibt die Liste ab ihrem Anfang als `name\0ziel\0` je Eintrag (Name ohne `/`), nur ganze Einträge; Count wird die Länge der ganzen Liste, höchstens die Puffergröße | fest (`q9ioal` und das Kommando `alias` mit der Shell, wie beim vorhandenen IOMan) |
| `Q$Config` (166), erweiterte Pfadtabelle | In beiden Tabellen. Einziger Code `IC_PATHSZ` (1): Der Parameter zeigt auf die Zahl der lokalen Pfade über die ersten 32 hinaus. Der IOMan legt dafür `Q9_IoProc.ext_path_table` an (Systemspeicher, Einträge zu 4 Byte; `ext_paths` = Blockgröße / 4 nach der Rundung des Kernels, 33 → 36), kopiert beim Vergrößern die Einträge und gibt die Tabelle beim Prozessende frei. Gleiche Größe: keine Änderung; kleinere: `QErr$Param`; anderer Code: `QErr$UnkSvc`. Lokale Pfadnummern 32 … 31 + `ext_paths` stehen in der Tabelle; `Q$Open`/`Q$Dup` nehmen die niedrigste freie Nummer, auch dort | fest (`q9iocf`; mit dem Wert statt eines Zeigers liest der vorhandene IOMan eine niedrige Adresse und reserviert zufällige Größen) |
| `Q$TranPN`, `Q$CIOProc`, `Q$IODel` | `Q$TranPN`: Systempfadnummer zu einem lokalen Pfad eines Prozesses (`QErr$BPNum`, wenn er nicht offen ist). `Q$CIOProc`: Kopie des I/O-Prozessdeskriptors eines Prozesses, höchstens die gewünschte Anzahl Byte; Prozess-ID 0 ist hier nicht der Aufrufer (`QErr$IPrcID`, 0xE0). `Q$IODel`: `QErr$ModBsy` (0xD1), solange ein Gerät das Modul als Dateimanager, Treiber oder Deskriptor nutzt. `Q$SGetSt` ist `Q$GetStt` mit einer Systempfadnummer | fest (`q9iosv`, `q9iol t<n>`; der x86-Kernel ruft `Q$IODel` bisher nicht) |
| Pfadnummern im Systemzustand | Aufrufer im Systemzustand (Privileg 0 im Code-Selektor des Registerrahmens; Systemmodule, Dateimanager, der Kernel selbst) verwenden Systempfadnummern: `Q$Open`/`Q$Create` liefern die Nummer der Pfadtabelle, Lesen, Schreiben, Status und `Q$Close` nehmen sie; `Q$Dup` liefert dieselbe Nummer mit einem Abbild mehr. Benutzerzustand: lokale Nummern 0 … 31 aus `Q9_IoProc.paths` | fest (`q9iol` im Systemzustand: der vorhandene IOMan liefert dort Pfad 1 statt 0, ein Kind ohne geerbte Pfade erreicht ihn über diese Nummer) |
| Parameterblöcke | Aufbau je Dienst (`Q$Open`: Name, Modus, Pfad zurück …), auf 2 Byte gepackt | fest (`include/q9iosvc_32.h` mit Feldvergleich; von `ioman/paramblock/` benutzt) |

## 3. Prozesse

| Punkt | Festlegung | Status |
|---|---|---|
| `Q$Iofork` (132) | Der Kernel ruft ihn bei jeder Prozessanlage im Systemzustand: Eltern-ID (+12), Kind-ID (+16), Zahl der zu erbenden Pfade (+20) | fest (`q9k_task.c`, `Q9X_IOFORK_*`) |
| `Q$Ioexit` (133) | beim Prozessende: Prozess-ID (+12), erster zu schließender Pfad (+16); Bit 31 = Pfade behalten (`Q$Chain`) | fest (`Q9X_IOEXIT_*`, `Q9_IOEXIT_KEEP_PATHS`) |
| I/O-Daten des Prozesses | Zeiger auf den `Q9_IoProc` im Prozessdatensatz bei `+0x24`; er gehört dem IOMan | fest (`Q9X_PDA_IO`) |
| Wer setzt den Zeiger? | der IOMan in `Q$Iofork` (er legt den `Q9_IoProc` an), Freigabe in `Q$Ioexit`; der Kernel schreibt das Feld nie | fest (beobachtet: `Q$GIOProc` liefert denselben Zeiger, der im Prozessdatensatz bei `+0x24` steht; Kernel-Code liest/schreibt `Q9X_PDA_IO` nicht) |
| Threads | Die Threads eines Prozesses teilen seinen I/O-Prozessdeskriptor: Ein Pfad, den ein Thread öffnet, steht in derselben Pfadtabelle und kann von jedem Thread geschlossen werden. `Q9_IoProc.path_threads[]`, `exec_dir_thread` und `data_dir_thread` („representative process threads“ im Original) bleiben 0 | fest (`q9iothr`: Auch nach `Q$Open` und `Q$ChgDir` eines zweiten Threads setzt der vorhandene IOMan keines der Felder) |

## 4. Geräte und Pfade (im IOMan)

| Punkt | Festlegung | Status |
|---|---|---|
| Geräteliste | doppelt verkettete Liste von `Q9_DevList` im statischen Speicher des IOMan; Programme holen sie mit `Q$GetDL` (147: erster Eintrag bei +12, die übrigen über `next`) | fest (`q9iod`: das angemeldete Gerät wird mit beiden IOMans über `Q$GetDL` gefunden) |
| Pfadtabelle | systemweite Tabelle der Pfaddeskriptoren, Größe nach Abschnitt 1 | fest (Grundsatz), Layout intern |
| Sync-Wörter | `Q9_IoProc.sync` = `0x496F496F` („IoIo“, `Q9_IOPROC_SYNC`); `Q9_DevList.sync` setzt der vorhandene IOMan nicht (0) – Dateimanager verlassen sich also nicht darauf | fest (beobachtet mit `ioman`/`scf`) |
| Sperren | `Q9_DevList.lock` und `Q9_PathCom.lock` sind Sperrsätze zu 16 Byte wie die des Kernels (`Q$CrLk` … `Q$RelLk`, 134–137); der Besitzer bei `+4` ist eine Prozess-ID (`Q9_Lock.owner` ist `Q9_ProcessId`); das Gerät nutzt die Kernel-Sperre in `lock_id`. Der IOMan hält `Q9_PathCom.lock` während jedes Dateimanager-Aufrufs auf dem Pfad (Öffnen, Anlegen, `Q$ChgDir`, `Q$MakDir`, `Q$Delete`, Lesen, Schreiben, Status, Schließen) mit `Q$AcqLk`/`Q$RelLk`; ein zweiter Prozess auf demselben Pfad wartet, auch wenn der Dateimanager im Aufruf schläft. Eine Sperre, die der Aufrufer schon hält (verschachtelter Aufruf), wird weder erneut genommen noch freigegeben. `Q9_PathCom.cur_process` nennt den Aufrufer und bleibt danach stehen. Die Gerätesperren nimmt der IOMan bei Pfadaufrufen nicht. `Q9_PD_SYSTATE` in `Q9_PathCom.state` setzt der IOMan bei jedem Aufruf nach dem Zustand des Aufrufers (SCF und rbf werten das Bit aus). Endet ein Prozess, während er in einem Dateimanager-Aufruf schläft, gibt `Q$IOExit` seine Pfadsperren zuerst weiter | fest (`q9iol`: während das Kind in `ReadLn` wartet, gehört die Pfadsperre dem Kind, danach ist sie frei; Gerätesperren frei; beides wie beim vorhandenen IOMan, der dazu ebenfalls schläft und weckt) |
| Gerätedeskriptor | I/O-Teil `Q9_DevDesc` am `exec`-Offset des Deskriptors; danach Konstanten von Dateimanager und Treiber | fest (`q9io_32.h`) |
| Statischer Speicher | IOMan legt den statischen Speicher von Dateimanager, Treiber und logischer Einheit an (Größe `data` des Moduls) und füllt ihn mit `Q$InitData`; `fm_globals`/`drv_globals` = Blockanfang, `fm_static`/`drv_static`/`unit_static` = Anfang + `share` des Moduls (beim Dateimanager seine Einsprungtabelle); danach ruft der IOMan einmal den `exec`-Einsprung des Dateimanagers (EBX = Globals, kein Argument, EAX = 0 bereit); den Treiber initialisiert der Dateimanager in seinem Attach-Einsprung. **Geteilt** wird: der Speicher des Dateimanagers von allen Geräten dieses Dateimanagers (angelegt und initialisiert mit dem ersten), der des Treibers von Geräten mit demselben Treiber am selben Port, der der logischen Einheit von Geräten mit demselben Treiber, Port und derselben Einheitennummer; freigegeben wird er mit dem letzten dieser Geräte. Ein Deskriptor ohne Treibernamen (`pipe`) hat keinen Treiber | fest (Meilenstein 2 mit `rbf`/`ram`; Teilen beobachtet beim vorhandenen IOMan: `spf` für `ip0`/`spne0`, `scf` für `t1`/`t2` geteilt, `sc16550` für `t1`/`t2` nicht (andere Ports), `pkdvr` und Einheit der Pseudoterminals `pkm`/`pks` geteilt; ohne Teilen startet SPF `spf_rx` doppelt und pkman meldet `E_DEADLK`) |
| Gerätebenutzer | `intended_users` zählt Benutzer (jedes `Q$Attach`, jeder Pfad); `use_count` zählt offene Pfade. Jedes Attach eines bekannten Geräts ruft den Attach-Einsprung erneut, jede Freigabe den Detach-Einsprung; das Gerät endet, wenn `intended_users` ohne offene Pfade 0 wird. Eine RAM-Disk behält ihre Dateien deshalb nur, solange jemand sie hält (`Q$Attach`) | fest (Meilenstein 2) |
| Gerätesperre | `lock_id` zeigt auf eine eigene Sperre (hier aus `Q$CrLk`); die eingebettete `lock` bleibt leer. Der IOMan nimmt die Gerätesperre um Attach und Detach nicht. Ein neues Gerät steht erst nach dem Attach-Einsprung in der Geräteliste; zwei gleichzeitige erste Anmeldungen desselben Geräts ließen sich mit den vorhandenen Dateimanagern nicht herbeiführen: rbf schläft im Attach nicht (erst beim Öffnen), SPF nur kürzer als einen Takt | fest (wie beim vorhandenen IOMan beobachtet; `q9iodl` mit `/h0` und mit `/ip0`: Eltern und Kind melden gleichzeitig an und bekommen bei beiden IOMans denselben Geräteeintrag) |
| `Q9_DevList.cur_process` | Aufrufer des letzten Attach (eingetragen vor dem Attach-Einsprung), 0 nach einem Detach; `Q$Open`/`Q$Close` enthalten je ein Attach/Detach | fest (`q9iol t<n>`, wie beim vorhandenen IOMan) |
| Nicht teilbare Geräte | Modusbit „non-sharable“ ohne „directory“: nur ein offener Pfad | fest (Grundsatz) |

## 5. IOMan ↔ Dateimanager

| Punkt | Festlegung | Status |
|---|---|---|
| Dispatch-Tabelle | im statischen Speicher des Dateimanagers (`fm_static`) am `share`-Offset: Anzahl, dann bis zu 16 **absolute** Einstiegsadressen in der Reihenfolge von `q9fman_32.h` | fest (Handbuch; beobachtet bei `scf`: `share` = 0, Anzahl 16, Adressen im Modul) |
| Parameter | zwei: Parameterblock des Aufrufers und Pfaddeskriptor; bei Attach/Detach Geräteeintrag | fest |
| Aufrufkonvention | 1. Parameter (Parameterblock) in EAX, 2. Parameter (Pfaddeskriptor bzw. Geräteeintrag) auf dem Stapel; Ergebnis (Fehlernummer) in EAX; EBX = globale statische Daten des Dateimanagers (`fm_globals`) | fest (Ultra C Processor Guide, Kap. „Pentium and 80x86“: „Register Usage“, „Passing Arguments to Functions“) |
| Erhaltene Register | nicht dokumentiert; der IOMan sichert vor dem Aufruf alles außer EAX und stellt ESP danach selbst wieder her | fest (Vorsichtsregel wie `Q9X_NativeService`) |
| Pfadname | `Q9_PathCom.name_part` zeigt auf den **vollständigen** Pfadnamen (`/t1`); der Dateimanager zerlegt ihn selbst (SCF liefert `QErr$BPNam`, wenn er nur den Rest hinter dem Gerätenamen bekommt) | fest (Meilenstein 1 mit `scf`) |
| Gerätename | Der Gerätename eines absoluten Namens endet am ersten Zeichen, das kein Namenszeichen ist (Buchstaben, Ziffern, `_`, `.`, `$`, wie bei `Q$PrsNam`): `/hc1@` (ganzes Gerät) und `/ip0#1` (SPF) nennen die Geräte `hc1` und `ip0`; den Rest liest der Dateimanager aus dem vollständigen Namen | fest (`dir` öffnet `/hc1@`, SPF `/ip0#1`; der vorhandene IOMan zerlegt mit `Q$PrsNam`) |
| Schließen | Bei jedem `Q$Close` senkt der IOMan zuerst `open_count` und ruft dann den Close-Einstieg des Dateimanagers; der Dateimanager gibt bei Zähler 0 seine eigenen Mittel frei (SCF: 256-Byte-Puffer je Open); erst dann gibt der IOMan den Pfaddeskriptor frei | fest (Meilenstein 1 mit `scf`; sonst bleiben je Pfad 256 Byte liegen) |
| `Q$GIOProc` | Prozess-ID 0 bedeutet den aufrufenden Prozess (so ruft SCF ihn in seinem Close-Einstieg) | fest (Meilenstein 1 mit `scf`) |
| `Q$GetStt` `SS_DEVTYPE` (0x2F) | beantwortet der IOMan selbst, nicht der Dateimanager: Der Parameter zeigt auf zwei u16, Gerätetyp und Geräteklasse aus dem Pfaddeskriptor; alle anderen Codes gehen an den Dateimanager | fest (Kindprogramm `echo` fragt ihn auf seinen Pfaden ab; SCF kennt den Code nicht) |
| `Q$GetStt` `SS_DEVNAME` (0x0E) | beantwortet der IOMan selbst: Der Parameter zeigt auf einen Block, dessen erstes u32 der Puffer ist; hinein kommt der Name des Gerätedeskriptors ohne `/` mit NUL (für einen Aufrufer im Benutzerzustand prüft der IOMan die Namenslänge mit `Q$ChkMem`) | fest (`q9iogs`; `pd` und `dir` fragen ihn; rbf kennt den Code nicht) |
| `Q$GetStt`/`Q$SetStt` `SS_PATHOPT` (0) | gehen an den Dateimanager; der Parameter zeigt auf `{u32 Größe, Zeiger auf Puffer}` (`gs_popt_pb`). Der Dateimanager verlangt mindestens die Größe seiner Optionen und schreibt die kopierte Größe in das erste Feld zurück: SCF 0x1A2 Byte (darunter `QErr$Param`, 0xE1), rbf 88 Byte (darunter 0xB2, „buffer too small“) | fest (`q9iot` mit 420 Byte, `q9iod` mit 128 Byte, mit beiden IOMans; Grenzen 0x1A2/0x1A1 und 88/87 geprüft) |
| `Q$Dup` | Die neue lokale Nummer verweist auf denselben Systempfad; Edition 1 nimmt die niedrigste freie Nummer, Edition 2 die gewünschte (ein dort offener Pfad wird vorher geschlossen). Für jedes weitere Abbild eines Pfads – `Q$Dup`, ein an ein Kind vererbter Pfad oder ein vererbtes Standardverzeichnis, die Startpfade 1 und 2 – erhöht der IOMan `open_count` und ruft dann den Dup-Einsprung des Dateimanagers mit gehaltener Pfadsperre (fehlt er, ist nichts zu tun) | fest (Testmodul `q9iot`; `q9iopp`: pipeman zählt dort die Benutzer einer Pipe, ohne den Aufruf gibt das erste Close eines Kindes die Pipe frei, die der Elternprozess noch liest) |
| Rückruf | `Q9_PathCom.callback` mit den Codes `Q9_IOCB_*`, wenn `Q9_PD_CALLBACK` gesetzt ist; damit gibt ein Dateimanager die Pfadsperre ab, während er auf eine andere Sperre wartet | bewusst **nicht angeboten**: Der vorhandene IOMan setzt `Q9_PD_CALLBACK` und trägt einen Rückruf ein (`q9iol`), aber keiner der vorhandenen Dateimanager (`cdfm`, `nullfm`, `pcf`, `pipeman`, `pkman`, `rbf`, `scf`, `spf`) liest `pd_callback` (+0x44) oder prüft das Bit. Ohne einen Nutzer ließen sich Aufrufkonvention und Wirkung nicht prüfen; unser IOMan setzt deshalb nur `Q9_PD_SYSTATE` |
| Warten im Dateimanager | Ein Dateimanager, der auf einen anderen Prozess am **selben Pfad** wartet, gibt die Pfadsperre ab, solange er schläft; sonst wartet der andere Prozess für immer im `Q$AcqLk` des IOMan. Beispiel: Leser und Schreiber einer anonymen Pipe teilen sich einen Pfad (`a ! b` in der Shell), und das Lesen wartet auf Daten. Der vorhandene `pipeman` macht das ohne Kerneldienst, wie `F$WaitLk` von OS-9000: Er gibt `Q9_PathCom.lock` an seinen ersten Wartenden weiter (Besitzer = dessen ID, `Q$AProc`) oder gibt sie frei (Besitzer 0), reiht sich selbst nach Priorität in die Sperre ein, schläft mit `Q$Sleep` (0 Ticks) und ist beim Aufwachen wieder Besitzer – das `Q$RelLk` der anderen Seite übergibt ihm die Sperre. Wacht er ohne Sperre auf (Signal), liefert er 0xE9 mit dem Signal. Der IOMan gibt die Sperre nach dem Aufruf wie üblich frei | fest (`q9iopp` Schritt `readln-b`: Das Lesen wartet im `pipeman`, bis das Kind „d“ durch denselben Pfad schreibt; mit beiden IOMans gleich; Trace: `Q$Sleep` des Lesers, während er die Sperre hält, danach gelingt das `Q$AcqLk` des Kindes) |
| Relative Namen | ein Name ohne `/` nutzt das Standardverzeichnis des Aufrufers: `Q9_IoProc.exec_dir` mit dem Ausführungsbit (4) im Modus, sonst `data_dir`; das Gerät dieses Pfads wird über den Namen seines Deskriptors erneut angemeldet, `Q9_PathCom.dir_path` zeigt auf den Verzeichnispfad; der Name geht unverändert an den Dateimanager; ohne Standardverzeichnis: `QErr$BPNam` | fest (Testmodul `q9iod`) |
| `Q$ChgDir` | Pfad über den ChgDir-Einsprung des Dateimanagers, bleibt offen als `exec_dir` (Ausführungsbit) oder `data_dir`; das bisherige wird geschlossen | fest (`q9iod`) |
| `Q$MakDir`, `Q$Delete` | Pfad nur für den MakDir-/Delete-Einsprung mit dem Block des Aufrufers, danach in jedem Fall wieder freigegeben | fest (`q9iod`) |
| `Q$Create` auf einen vorhandenen Namen, `Q$Seek`, `SS_POS`, `SS_SIZE` | gehen mit dem unveränderten Block des Aufrufers (samt Modus und Rechten) an den Dateimanager. rbf von OS-9000 legt eine vorhandene Datei leer neu an, außer der Modus enthält `FAM_NOCREATE` (0x400; dann `E$CEF`, 0xDA); `SS_POS` und `SS_SIZE` erwarten einen Block `{u32 Wert}`, `Q$SetStt` mit `SS_SIZE` kürzt | fest (`q9iod`: Position, Seek, Größe, Kürzen auf 4 Byte, beide Arten von Create, mit beiden IOMans) |
| `Q$Attach`, `Q$Detach` | Benutzerdienste: Attach liefert den Gerätetabelleneintrag bei +18; Detach gibt einen Benutzer zurück (bei offenen Pfaden zuerst `intended_users` = `use_count`) | fest (`q9iod`) |
| `Q$IOFork`, `Q$IOExit` | das Kind erbt `exec_dir`/`data_dir` als weitere Abbilder (`open_count` + 1); beim Ende werden sie wie die Pfade geschlossen | fest |

## 6. Dateimanager ↔ Treiber

Die Schnittstellen zwischen Dateimanager und Treiber stehen in
[SCF](../../include/q9scfdrv.h) und [RBF](../../include/q9rbfdrv.h).
IOMan übergibt die Anfragen an den Dateimanager.

## 7. Erster Meilenstein

Mit unserem Kernel, unserem IOMan und den **vorhandenen** Modulen `scf`,
`picsub`, `sc16550` und `t1`: Das Testmodul `q9io` öffnet `/t1`, schreibt eine Zeile
und schließt den Pfad. **Erreicht** (PR #15): `q9io` schreibt `q9io: hello through SCF`,
der Test endet ohne Speicherleck und verhält sich wie der vorhandene IOMan.

## 8. Tests

`kernel/ports/x86/run_qemu_orig.sh` mit `<ioman> scf picsub sc16550 t1`:

- `q9io` – Öffnen, Schreiben, Schließen
- `q9io` mit `Q9X_PARAMS="echo hello from echo"` und den Modulen `echo csl` – Kindprogramm auf drei geerbten Pfaden
- `q9iot` mit `Q9X_INPUT="hello\rxyz"` – Öffnen, `Q$Dup`, `Q$WritLn`, `Q$GetStt`/`Q$SetStt`, `Q$ReadLn`, `Q$Write`, `Q$Read`, zweimal Schließen; jeder Schritt wird mit seiner Fehlernummer ausgegeben
- `q9iod` mit den Modulen `rbf ram r0` – RAM-Disk: `Q$Attach`, Datei anlegen/schreiben/lesen, ihre Pfadoptionen, Position, `Q$Seek`, Größe und Kürzen, Anlegen eines vorhandenen Namens (mit und ohne `FAM_NOCREATE`), `Q$MakDir`, `Q$ChgDir`, Anlegen/Öffnen/Löschen über relative Namen, `Q$Delete`, `Q$Detach` (Meilenstein 2)

- `q9iol` (Systemzustand) mit `Q9X_INPUT='hello\r'` und `Q9X_INPUT_DELAY=4`, mit `Q9X_PARAMS=s` als Gegenprobe über einen zweiten eigenen Pfad – Pfadsperre und `cur_process` während und nach einem Dateimanager-Aufruf, der schläft; Gerätesperren

- `q9iosv` – Dienst-Tabellen: Dienste nur für den Systemzustand aus dem Benutzerzustand, `Q$CIOProc`, `Q$SGetSt`, Blockedition 2 bei `Q$Close`; das Kind `q9iol t<n>` prüft im Systemzustand `Q$TranPN`, `Q$GIOProc` und `Q$IODel`
- `q9iothr` – Thread-Felder: ein zweiter Thread öffnet einen Pfad (mit `Q9X_PARAMS=d` und den Modulen `rbf ram r0`: wechselt das Ausführungsverzeichnis); `Q$CIOProc` zeigt die Felder
- `q9ioal` – Aliasliste: definieren, lesen (auch mit kleinem Puffer), über Aliase öffnen und anmelden, neu definieren, löschen
- `q9iocf` – `Q$Config` `IC_PATHSZ`: Zahl der möglichen Duplikate ohne und mit erweiterter Pfadtabelle (16, gleiche Größe, kleiner, 33), unbekannter Code
- `q9iogs` (mit `rbf ram r0`) – geräteunabhängige Statuscodes auf `/t1` und einer Datei von `/r0`
- `q9iopp` (mit `pipeman pipe`) – Pipe: schreiben, lesen, duplizieren, ein Kind schreibt durch die geerbte Pipe; ein Lesen, das wartet, bis ein zweites Kind durch denselben Pfad schreibt
- `q9iomp` – Pufferprüfung: Schreiben aus dem Kernel, Lesen in den Modulcode, Pfadoptionen in den Kernel, `Q$CIOProc` in den Modulcode
- `q9iodl` – zwei gleichzeitige Anmeldungen eines Geräts: `/h0` (rbf auf der Platte, `Q9X_COMPARE_DISK`) und mit `Q9X_PARAMS=s` `/ip0` (SPF nach `mbinstall`)

`ioman/paramblock/run_compare.sh` (mit `Q9X_ORIG_DIR`) lässt alle Tests mit beiden IOMans laufen und vergleicht die Schrittzeilen, das Testergebnis und ein vom Kernel gemeldetes Speicherleck. Alle enden mit derselben Ausgabe wie mit dem vorhandenen IOMan; ausgenommen sind nur die Zeilen des bewusst nicht angebotenen Rückrufs (Punkt 8) und der Pufferprüfung bei `Q$CIOProc` (Punkt 12).

## 9. Praxistest mit dem Original-System

Mit dem vorhandenen OS-9000-Plattenabbild und dem Original-`init` (`Q9X_BOOT=orig`, Konsole mit
`Q9X_CONSOLE=/t1` auf COM1, siehe `kernel/ports/x86/README.md`) läuft das System mit unserem IOMan
so wie mit dem vorhandenen:

- Start der Shell `mshell` mit Alias `/dd`, `chd`/`chx`, Verzeichnisse von `/hc1` und `/dd/SYS`, `pd`,
  Pipe in der Shell (`echo … ! count`), Ausgabeumleitung, `copy`, `del` und `list` auf der Platte –
  gleiche Ausgabe wie mit dem vorhandenen IOMan, gleicher Speicherrest am Ende;
- mit der unveränderten Startzeile und dem SPF-Netzwerk (NE2000 `ne2k_isa,iobase=0x340,irq=9`,
  `Q9X_HOSTFWD=2323:23,2121:21` und `pkman pkdvr pk telnetd telnetdc ftpd ftpdc login` im
  Bootfile): Telnet von außen mit Anmeldung, `procs`, `dir` und Abmeldung auf einem Pseudoterminal;
  FTP mit Anmeldung, `SYST`, `PWD`, `LIST` und `RETR` im aktiven Modus (`SYS/motd` kommt mit
  derselben Prüfsumme an) – Ausgaben wie mit dem vorhandenen IOMan bis auf Zeitwerte.

## Offene Punkte – Übersicht

1. ~~Parameterblöcke der I/O-Dienste~~ – geklärt, siehe Abschnitt 2
2. ~~Aufrufkonvention der Dateimanager-Einstiege~~ – geklärt, siehe Abschnitt 5
3. ~~Sync-Wörter~~ – geklärt, siehe Abschnitt 4
4. ~~Lage von Geräteliste und Pfadtabelle bestätigen~~ – geklärt, siehe Abschnitt 4 (`Q$GetDL`, `Q$GetPD`)
5. ~~Wer den I/O-Zeiger setzt~~ – geklärt, siehe Abschnitt 3
6. ~~Rolle der Thread-Felder in `Q9_IoProc`~~ – sie bleiben 0, wie beim vorhandenen IOMan, siehe Abschnitt 3
7. ~~Sperren: Besitzerfeld und das Nehmen der Sperren um Dateimanager-Aufrufe~~ – Prozess-ID; der IOMan hält die Pfadsperre während jedes Dateimanager-Aufrufs, siehe Abschnitt 4
8. ~~Rückruf (`callback`)~~ – bewusst nicht angeboten: Keiner der vorhandenen Dateimanager nutzt ihn (Maschinencode von `cdfm`, `nullfm`, `pcf`, `pipeman`, `pkman`, `rbf`, `scf`, `spf`), siehe Abschnitt 5. Neu zu prüfen, sobald ein Dateimanager ihn verwendet
9. ~~`Q$GetStt` mit dem Pfadoptionscode auf `/t1` liefert `QErr$Param`~~ – geklärt, siehe Abschnitt 5 (`SS_PATHOPT`): Der Code ist 0, der Block wie angenommen; SCF verlangt einen Puffer von mindestens 0x1A2 Byte, getestet waren nur 1 … 128. Das `0xB2` von rbf ist `E_BUF2SMALL`: rbf verlangt mindestens 88 Byte
10. ~~`Q9_DevList.cur_process`~~ – wie beim vorhandenen IOMan: Jedes Attach (auch das in `Q$Open`) trägt den Aufrufer ein, bevor der Attach-Einsprung des Dateimanagers läuft; jedes Detach (auch das in `Q$Close`) setzt 0; Lesen und Schreiben ändern das Feld nicht (`q9iol`, `q9iol t<n>`: 2 → Attach 3 → Detach 0 → Open 3 → Close 0)
11. ~~Dienste nur für den Systemzustand~~ – zwei Dienst-Tabellen wie beim vorhandenen IOMan, dazu `Q$TranPN`, `Q$CIOProc`, `Q$SGetSt` und `Q$IODel`, siehe Abschnitt 2
12. ~~Pufferprüfung~~ – wie beim vorhandenen IOMan: Für einen Aufrufer im Benutzerzustand ruft der IOMan vor dem Dateimanager `Q$ChkMem` (6) für den Datenpuffer von `Q$Read`/`Q$ReadLn` (Modus 3) und `Q$Write`/`Q$WritLn` (Modus 1) mit der Byteanzahl; im Systemzustand prüft er nicht. Statusparameter prüft der Dateimanager selbst: Ist `Q9_PD_SYSTATE` gelöscht, holt SCF bei `Q$GetStt`/`Q$SetStt` `SS_PATHOPT` den Prozess (`Q$FindPD`) und prüft den Optionspuffer mit seiner eigenen Größe (0x1A4 bzw. 0x1A2). Die Folge der Kerneldienste ist für `q9iot` dieselbe wie mit dem vorhandenen IOMan (Trace). Der Kernel prüft mit `Q$ChkMem` Bereiche gegen den Speicher des Prozesses (eigener Speicher, Module lesend, Datenmodule schreibend): Ein Puffer im Kernel oder ein Lesepuffer im Modulcode wird mit `QErr$BPAddr` (0xD2) abgewiesen, bei beiden IOMans gleich (`q9iomp`). Abweichung: Unser IOMan prüft auch den Puffer von `Q$CIOProc`, der vorhandene nicht (er überschreibt einen Puffer im Modulcode)
13. ~~Aliasliste und Konfiguration~~ – `Q$Alias`, `Q$RdAlst` und `Q$Config` wie beim vorhandenen IOMan, siehe Abschnitt 2
