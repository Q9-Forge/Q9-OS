# Q9-IOMan

I/O-Manager des Q9-Systems (Modulname `ioman`). Er verwaltet die Pfadtabelle, ordnet Namen
über ihr Präfix einem Backend zu (`/dd/…` → Backend für `/dd`) und reicht die
Pfadoperationen an dieses Backend weiter. Namen, die kein Backend übernimmt, gehen an das
Gerät gleichen Namens: Der Manager bindet Gerätedeskriptor, Dateimanager und Treiber und
leitet die Pfaddienste an den Dateimanager weiter.

English version: [README.md](README.md)

| Ordner | Inhalt |
|---|---|
| [core/](core/) | Pfadtabelle und Backend-Verwaltung für ARM64, RV64 und 68K. Die Pfadhilfen in `paths.h` verwenden beide modernen Schnittstellen. |
| [native/](native/README.md) | Gemeinsame Anbindung für ARM64 und RV64 |
| [paramblock/](paramblock/README.md) | Parameterblöcke und Geräteverwaltung für x86 und ESP32 |
| [ioman_68k/](ioman_68k/) | 68K-Registerrahmen, Moduleinstieg und Geräteschicht |
| `tests/` | Hosttests: `test_q9ioman.c` (Kern und Rahmen), `test_q9ioman_68k_device.c` (Geräteschicht, 92 Prüfungen); Emulatortest `q9ioman_68k_emutest.a` mit Prüfliste `q9ioman_68k_emutest.py` (92 Prüfungen) |
| `docs/` | [Kernel-Schnittstelle](docs/kernel_interface_de.md), [Geräteschicht](docs/device_layer_de.md), [Stand und offene Punkte](docs/status_de.md) |

### Dateien in `ioman_68k/`

| Datei | Inhalt |
|---|---|
| `q9ioman_68k.c/.h` | Registerrahmen lesen/schreiben, Dienste dekodieren, an den Kern weiterreichen |
| `q9ioman_68k_entry.a` | Modul-Einstieg, alle Dienst-Einsprünge, Prozess-Pfadnummer ↔ Systempfadnummer |
| `q9ioman_68k_target.c/.h` | Verteiler: Attach/Detach, Open/Create (Backend oder Gerät), Pfaddienste |
| `q9ioman_68k_module.c/.h` | Gerätedeskriptor, Treiber und Dateimanager prüfen und zerlegen |
| `q9ioman_68k_bind.c/.h` | Gerät binden: drei Module linken und prüfen, bei Fehler alles zurücknehmen |
| `q9ioman_68k_devtab.c/.h` | Gerätetabelle mit `Q$Attach`/`Q$Detach`, Static Storage, Treiber-Init/-Term |
| `q9ioman_68k_pathdesc.c/.h` | Pfade über Dateimanager: Pfaddeskriptor, Pfadliste des Geräts, Weiterleitung |
| `q9ioman_68k_kernel.h/.a` | Kernel-Adapter (Link, UnLink, Speicher, Treiber- und Dateimanager-Aufruf) |
| `q9ioman_68k_runtime.a` | Laufzeithilfe des C-Compilers (32-Bit-Multiplikation) |
| `q9ioman_68k_test.c`, `q9ioman_68k_testsvc.a` | nur Testbau: Backend `/q9t` und Testdienste `$75`–`$77` |

## Bauen

```sh
make test                                          # Hosttests mit dem Host-Compiler
make module Q9_SDK=/pfad/zum/Q9SDK                # 68k-Modul build/ioman mit QCC
make clean; make module Q9_TEST_BACKEND=1 Q9_SDK=… # Testmodul (nie ausliefern)
```

Die Modulkette ist `qcpp → qcir → qir68k → qr68k → ql68k` (Codeerzeugung mit `-peephole`).
Das Modul ist ein Systemmodul (Typ 12, Attribute re-entrant und Systemzustand). Sprünge
zwischen den Dateien sind 16 Bit weit; die Link-Reihenfolge im Makefile ist deshalb
festgelegt.

## Stand

Fertig und getestet:

- Pfadtabelle mit Öffnen, Anlegen, Operation und Schließen; Backend-Register mit
  Präfix-Routing; Prüfung des Zugriffsmodus (`Q9_ERR_BMODE`)
- 68k-Einstieg für alle Dienste `Q$Create` … `Q$Close` sowie `Q$Attach` und `Q$Detach`;
  Programme sehen ihre Prozess-Pfadnummern 0–31
- Gerätedeskriptor, Treiber und Dateimanager werden gelinkt und geprüft (Tabellenlage aus
  dem Modulkopf, alle Offsets gegen die Modulgröße)
- Gerätetabelle: Das erste Attach ruft Treiber-Init, weitere zählen Benutzer, das letzte
  Detach ruft Treiber-Term; Fehler werden vollständig zurückgenommen
- Pfade über Dateimanager (Systempfade 33–62): Pfaddeskriptor mit den Optionen des
  Deskriptors, Verkettung in der Pfadliste des Geräts, Weiterleitung aller Pfaddienste
- Emulator (68k-Kernel, beide Varianten): 92/92 Prüfungen, u. a. Konsole über einen
  vorhandenen SCF-Dateimanager, Lesen einer Datei von `/dd` über RBF, Schließen offener
  Pfade beim Prozessende, zwei Prozesse gleichzeitig auf `/dd` sowie Namens-, Seek- und
  Statusdienste an einer eigenen Datei (Verzeichnis anlegen, Create, Delete, ChgDir,
  `Q$SGetSt` über ihre Systempfadnummer) sowie I/O-Aufrufe aus dem Systemzustand über
  Systempfadnummern

Der Emulatortest läuft als erstes Programm (`sysgo`) eines Wegwerf-Bootabbilds zusammen mit
dem Testmodul (`Q9_TEST_BACKEND=1`). `kernel/kernel_68k/tools/ioman_emu_test.sh` baut
Kernel und Testmodul, setzt das Abbild zusammen, lässt es laufen und wertet das Konsolenlog mit
`tests/q9ioman_68k_emutest.py` aus.

Offene Punkte und Entwurfsfragen: [docs/status_de.md](docs/status_de.md).
