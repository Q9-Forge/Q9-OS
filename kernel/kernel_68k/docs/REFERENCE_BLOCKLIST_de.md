# Sperrliste: verbleibende Fremdverweise in kernel_68k

Englische Hauptfassung: [REFERENCE_BLOCKLIST.md](REFERENCE_BLOCKLIST.md)

Stand 2026-12-17.

Code, Kommentare und Doku des 68k-Kernels sprechen nur vom Q9-System. Die Stellen unten nennen
noch ein fremdes Produkt, Werkzeug oder Herstellermodul. Sie sind keine bloße Formulierung:
Jede ist eine echte Abhängigkeit des Baus oder der Tests oder ein Wert, auf den sich andere Module
verlassen können. Sie bleiben, bis der Ersatz aus der letzten Spalte da ist; neue Verweise dürfen
nicht dazukommen.

| # | Was | Wo | Warum es bleibt | Ersatz |
|---|---|---|---|---|
| 1 | Fremde Werkzeugkette (C-Compiler, Assembler `r68`, Linker `l68`, Bautreiber, unter Wine); Variable `MWOS`, `os9-toolchain.sh`, `wineprefix-os9` | `build.sh` (`Q9M_TOOLCHAIN=mw`), `README*.md` (Variablentabelle) | Seit 17.12.2026 nur noch als zweite Werkzeugkette: der Standardbau des Abbilds nimmt QCC (`Q9M_TOOLCHAIN=qcc`, [QCC-Baustatus](QCC_BUILD_STATUS_de.md)); `mw` liefert noch die Link-Map und `Q9M_SRCDEBUG` | Map-Ausgabe in `ql68k`, dann `mw` entfernen |
| 2 | Abbildwerkzeug `os9` (Variable `OS9`: `format`, `makdir`, `copy`, `attr`, `gen`) | `tools/*_test.sh`, `tools/mkbootfile.sh`, `README*.md` | Die Tests bauen ihre Plattenabbilder damit | Eigenes Abbildwerkzeug (`tools/image`), dann Variable `Q9_IMGTOOL` |
| 3 | Fertige Bootdatei und Herstellermodule: `REFBOOT` (`OS9Boot.noprot.test`), `vendor_*.mod` (`tools/extract_refmods.py`), Befehle aus der Installation der Werkzeugkette (`OS9/68000/CMDS`: `math`, `csl`, `mshell`, `echo` …) | `tools/*_test.sh`, `tools/boot_modules_68k.conf`, `tools/kernel_regress.sh`, `README*.md` | Die Regression braucht ein funktionierendes Init-Modul, Manager, Treiber und eine Shell | Eigene Module, sobald vorhanden (Init, I/O-Manager, RBF/SCF, Treiber, Shell) |
| 4 | Test-Erweiterungsmodul `os9p2` | `tests/modules/os9p2.a`, `build.sh`, `install.sh`, `tools/login_shell_test.sh`, `q9m68k_entry.a` (Testdienste `$72`/`$73`), Testmodule `p2test`, `uaccttest`, `iomvtest`, Doku | Die Erweiterungsliste des benutzten Init-Moduls nennt dieses Modul; der Name muss passen | Umbenennen (z. B. `q9p2`) zusammen mit einem eigenen Init-Modul |
| 5 | Wächter-Langwort des Systemstacks `$4A696D69` („Jimi“) | `q9m68k_config.h` (`Q9M_SYSSTK_GUARD`) | Wert aus Kompatibilitätsgründen übernommen; noch unklar, ob fremde Werkzeuge ihn prüfen | Entscheiden: für Kompatibilität behalten oder eigener Wert |
| 6 | Text der Stackgrößen-Warnung, `kernel: Warning - proc desc stack size [Init] too small, ignored` | `q9m68k_entry.a` (`Q9M_DiagSysStkText`) | Gleicher Wortlaut wie beim anderen System | Eigener Wortlaut (ändert das Kernel-Binary: eigene Änderung mit voller Regression) |

Nicht aufgeführt: das englische Wort „original“ im Sinn von „der Wert vorher“ (z. B. „restore the
original stdin“) und die allgemeinen Wörter „reference count“ / „dereference“.
