# Bau des 68k-Kernels mit QCC (Stand)

Englische Fassung: [QCC_BUILD_STATUS.md](QCC_BUILD_STATUS.md)

Stand 17.12.2026. Der Kernel und seine 28 Testmodule bauen mit QCC, dem Standard von `./build.sh`.
Wine und eine Referenzinstallation sind nicht nötig. Die volle Regression besteht, und das
68k-Abbild (`tools/image/68k/mk_full_image.sh`) nimmt standardmäßig den QCC-Kernel. Die
Referenz-Werkzeugkette bleibt als `Q9M_TOOLCHAIN=mw` verfügbar.

## Bau

`build.sh` benutzt für beide Werkzeugketten dieselben Quellen, Defines und Quellprüfungen. Mit `qcc`:

| Teil | Werkzeuge | Hinweise |
|---|---|---|
| C-Dateien | `qcpp` (`-D_OSK` plus die Defines der Variante), `qcir`, `qir68k -native -part -cpu=<cpu>`, `qo68k`, `qr68k -m<n>` | die erste Datei bekommt `-runtime` (gemeinsame Helfer `tc_mul_i32` …); eine Datei ohne Inhalt in der Variante entfällt (`q9m68k_dbg.c` im atomic-Kernel) |
| Einstieg, Testmodule | `qr68k` mit dem `-m` des Referenzbaus, `ql68k` | die 28 Testmodule sind byte-gleich mit dem Referenzbau |
| Laufzeit-Stub | `q9m68k_qccrt.a` | `_os_write` für die Konsolenausgabe des Laufzeitteils; wird nie aufgerufen |
| Link | `ql68k q9m68k_entry.r <C-Objekte> q9m68k_qccrt.r -s=q9m68k_debug.map` | keine C-Bibliothek, kein Datenbereich: QCC adressiert Statics PC-relativ; Link-Map im Format des Referenz-Linkers |
| `Q9M_SRCDEBUG` | `qcpp -lines` für die genannten Dateien, `ql68k -g` | `q9kernel.lines` aufgeteilt in je eine `<datei>.lines`, Adressen ab `Q9M_SYMBOL_BASE` |

Größe: rund 199 KB (development) und 183 KB (atomic) gegenüber 75 KB mit dem Referenz-Compiler.
Aufrufe zwischen den C-Dateien brauchen deshalb `bsr.l`, und QCC-Code für den Kernel braucht einen
68020 oder neuer (`Q9M_QCC_CPU`, Standard 68030). Die C-Defines richten sich weiter nach
`Q9M_CPU_TYPE`.

## Tests (17.12.2026)

| Test | Ergebnis |
|---|---|
| `tools/qcc_probe.sh` | 36 von 36 C-Dateien, Einstieg und 28 Testmodule |
| `tools/kernel_regress.sh` mit `Q9M_TOOLCHAIN=qcc` | alle 21 Stufen (Hosttests, Login-Tests beider Varianten, Lang- und Parallelläufe mit Speicherbilanz, Interrupt-Injektion mit 1-ms-Takt, Q$TLink, Debugger, Semaphoren, Alarme, eigener I/O-Manager, Proben) |
| `tools/image/68k/mk_full_image.sh` + `test_full_image.sh` (eigenes CB030-ROM, ohne `MWOS`) | 10/10, beide Varianten |

## Änderungen in Q9-QCC, die das möglich machten

- #115: `qir68k -cpu=<cpu>` und `qr68k -m<n>`. Ab dem 68020 sind Aufrufe zwischen Dateien `bsr.l`
  und Adressen `(name,pc)`. Weder `ql68k -a` (Sprungtabelle im Datenbereich) noch `-largedata`
  (nur Aufrufe innerhalb einer Datei) passen zu einem Systemmodul von 200 KB.
- #116:
  - Stack-Argumente externer und signierter Aufrufe liegen auf dem Stack statt im statischen
    Puffer `tc_extcall_tmp`. Der Puffer war nicht reentrant, und der Kernel ist auch in
    Systemaufrufen preemptiv.
  - `ql68k` gibt einer Trap-Bibliothek (Typ 11) den Programmkopf mit dem Namen hinter dem Code
    (`trapfail` ließ `Q$TLink` hängen).
  - `qcc --cpu` für den 68k.
- Vorher (01.12.2026): die Frontend-Lücken Q1 bis Q7 der ersten Probe (geklammerte Variable vor
  `*`, `sizeof` eines Ausdrucks, Array-Typedef, `extern`-Arrays, geklammerte Arraygröße,
  mehrzeiliger Initialisierer, String-Initialisierer eines statischen lokalen Arrays) und das
  Suffix `U` (KNOWN_BUGS #4).

## Offene Punkte

- Die Referenz-Werkzeugkette (`Q9M_TOOLCHAIN=mw`) braucht kein Bau und kein Test des Kernels mehr;
  sie kann aus `build.sh` entfernt werden (Punkt 1 der Blockliste).
- Ein QCC-Kernel für 68000/68010 bräuchte Fernsprung-Stücke im Linker (dort gibt es kein `bsr.l`).
- Codegröße: QCC-Code ist rund 2,6-mal so groß wie der Referenzbau (Stack-IR, volle
  Registersicherung je Funktion).
