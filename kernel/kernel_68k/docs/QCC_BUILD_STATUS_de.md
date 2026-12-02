# Den 68k-Kernel mit QCC bauen (Stand)

Englische Hauptfassung: [QCC_BUILD_STATUS.md](QCC_BUILD_STATUS.md)

Stand 2026-12-01. Ziel: Der Kernel baut wie die Manager und Treiber mit der QCC-Kette über qmake,
und die fremde Werkzeugkette verschwindet aus `build.sh` (Punkt 1 der
[REFERENCE_BLOCKLIST_de.md](REFERENCE_BLOCKLIST_de.md)).

## Probelauf

`tools/qcc_probe.sh` schickt jede C-Datei des Kernels durch `qcpp`, `qcir`, `qir68k -native -part`,
`qo68k` und `qr68k` und übersetzt `q9m68k_entry.a` und die Testmodule mit `qr68k`. Gebunden wird
noch nicht.

| QCC-Stand | C-Dateien | `q9m68k_entry.a` | Testmodule |
|---|---|---|---|
| SDK `DEVTOOLS/MACOS_ARM64/BIN` (2026-11-11) | 21 von 35 | ok | 28 von 28 |
| Q9-QCC `main`, lokale Builds (2026-11-30) | 26 von 35 | ok | 28 von 28 |
| Q9-QCC-Zweig `fix/qcir-kernel-constructs` (`bde3d87`, noch nicht in `main`), lokale Builds (2026-12-01) | 35 von 35 | ok | 28 von 28 |

Die Lücken Q1 bis Q7 unten stammen von den Builds vom 2026-11-30. Mit dem Zweig vom 2026-12-01
kommt jede Datei durch die Probe; ob der erzeugte Code stimmt, zeigt erst die volle Regression
eines gebundenen QCC-Kernels (Schritt 3 unten).

Die Werkzeuge im SDK hinken dem Compiler-Repo hinterher: Die neueren Builds können schon
wiederholte `extern`-Prototypen und `case`-Marken mit Hex-Zahlen oder Suffix. Achtung: Das neuere
`qir68k` nennt die Option `-native` (vorher `-os9`); `manager/*/build.sh` übergeben noch `-os9`.

## Anforderungen an Q9-QCC

Jeder Testfall ist eine vollständige Datei; `qcir` scheitert daran mit den Builds vom 2026-11-30.

| # | Konstrukt | Testfall | Meldung | Kerneldateien |
|---|---|---|---|---|
| Q1 | Variable in Klammern vor `*` oder `-` wird als Typumwandlung gelesen | `unsigned long f(unsigned long s) { return (s) * 32UL; }` (ebenso `(s) - 8UL`) | `unknown type name 's'` | event, icpt, sysmem (Adressmakros `(base + (i) * size)`) |
| Q2 | `sizeof` eines Ausdrucks | `struct S { char n[8]; }; int f(struct S *p) { return sizeof(p->n); }`, `sizeof(b[0])`, `sizeof x` | `unknown function 'sizeof'` | ringbuf, exctable, dbg |
| Q3 | Array-Typedef | `typedef char Chk[4]; int f(void) { return 0; }` | stilles `FAIL` | alarm, dbg (Größenprüfungen zur Übersetzungszeit) |
| Q4 | `extern`-Array-Deklaration | `extern unsigned long T[]; int f(void) { return 0; }` (ebenso `T[4]`) | stilles `FAIL` | cinit |
| Q5 | Arraygröße in Klammern in einem Strukturfeld | `struct S { char a[(2 + 3)]; }; int f(void) { return 0; }` | stilles `FAIL` | dbg |
| Q6 | Initialisierungsliste über mehrere Zeilen | `static const unsigned short T[] = {` Zeilenwechsel `2,` Zeilenwechsel `5` Zeilenwechsel `}; int f(int i) { return T[i]; }` | `bad or oversized array initializer` | exctable |
| Q7 | Zeichenketten-Initialisierung eines statischen lokalen Arrays | `int f(int i) { static const unsigned char m[] = "abc"; return m[i]; }` | `static local array initializers are not supported` | iopath (Q9-QCC KNOWN_BUGS #5 deckt nur Zahlenlisten ab) |

Ebenfalls wichtig: Q9-QCC KNOWN_BUGS #4 (ein Suffix `U`/`UL` lässt den Typ `int`; `-1 < 0U` ergibt
1). Der Kernel rechnet überall mit vorzeichenlosen Konstanten und Vergleichen; ein QCC-Kernel kann
also fehlerfrei übersetzen und trotzdem falsch rechnen. Die volle Regression muss bestehen, bevor
der QCC-Kernel den heutigen ersetzt.

Abgesehen von den Stellen, die Q1 bis Q7 treffen, kommt jede Funktion und Deklaration der 9 Dateien
durch `qcir`; weitere Probleme können sich noch im Backend und beim Binden zeigen.

## Nächste Schritte

1. Q9-QCC behebt Q1 bis Q7 (und KNOWN_BUGS #4) und stellt die Werkzeuge ins SDK.
2. Kernel: QCC-Bauskript (C-Teile mit `-native -part`, Einstieg mit `qr68k`, Binden mit `ql68k`)
   und ein `q9makefile` (all/test/clean ruft das Skript); `kernel` in die `SUBDIRS` der
   Repo-Wurzel.
3. Volle Regression mit dem QCC-Kernel (`tools/kernel_regress.sh`).
4. Die fremde Werkzeugkette aus `build.sh` entfernen; Punkt 1 der Sperrliste ist erledigt.
