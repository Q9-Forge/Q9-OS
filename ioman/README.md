# Q9-IOMan

I/O-Manager des Q9-Systems (Modulname `ioman`). Er verwaltet die
Pfadtabelle, ordnet Namen über ihr Präfix einem Backend zu (`/dd/…` →
Backend für `/dd`) und reicht die Pfadoperationen an dieses Backend weiter.
Namen, die kein Backend übernimmt, gehen an das Gerät gleichen Namens: Der
IOMan bindet Gerätedeskriptor, Dateimanager und Treiber und leitet die
Pfaddienste an den Dateimanager weiter.

| Ordner | Inhalt |
|---|---|
| `ioman_common/` | CPU-unabhängiger Kern: Pfadtabelle, Backend-Register, Weiterleitung, Fehlerabbildung auf `QErr$…`, residente Instanz |
| `ioman_68k/` | 68k-Anbindung: Registerrahmen, Modul-Einstieg, Geräteschicht (siehe unten) |
| `tests/` | Hosttests: `test_q9ioman.c` (Kern und Rahmen), `test_q9ioman_68k_device.c` (Geräteschicht, 81 Prüfungen); Emulatortest `q9ioman_68k_emutest.a` mit Prüfliste `q9ioman_68k_emutest.py` (59 Prüfungen) |
| `docs/` | [Kernel-Schnittstelle](docs/kernel_interface.md), [Geräteschicht](docs/device_layer.md), [Stand und offene Punkte](docs/status.md) (Englisch) |

### Dateien in `ioman_68k/`

| Datei | Inhalt |
|---|---|
| `q9ioman_68k.c/.h` | Registerrahmen lesen/schreiben, Dienste dekodieren, an den Kern weiterreichen |
| `q9ioman_68k_entry.a` | Modul-Einstieg, alle Dienst-Einsprünge, Umsetzung Prozess-Pfadnummer ↔ Systempfadnummer |
| `q9ioman_68k_target.c/.h` | Verteiler: Attach/Detach, Open/Create (Backend oder Gerät), Pfaddienste |
| `q9ioman_68k_module.c/.h` | Prüfen und Zerlegen von Gerätedeskriptor, Treiber und Dateimanager |
| `q9ioman_68k_bind.c/.h` | Gerät binden: drei Module linken und prüfen, bei Fehler alles zurück |
| `q9ioman_68k_devtab.c/.h` | Gerätetabelle mit `Q$Attach`/`Q$Detach`, Static Storage, Treiber-Init/-Term |
| `q9ioman_68k_pathdesc.c/.h` | Pfade über Dateimanager: Pfaddeskriptor, Pfadliste des Geräts, Weiterleitung |
| `q9ioman_68k_kernel.h/.a` | Kernel-Adapter (Link, UnLink, Speicher, Treiber- und Dateimanager-Aufruf) |
| `q9ioman_68k_runtime.a` | Laufzeithilfe des C-Compilers (32-Bit-Multiplikation) |
| `q9ioman_68k_test.c`, `q9ioman_68k_testsvc.a` | nur Testbau: Backend `/q9t` und Testdienste `$75`–`$77` |

## Bauen

```sh
make test                                          # Hosttests mit dem Host-Compiler
make module Q9_SDK=/pfad/zum/Q9-SDK                # 68k-Modul build/ioman mit QCC
make clean; make module Q9_TEST_BACKEND=1 Q9_SDK=… # Testmodul (nie ausliefern)
```

Die Modulkette ist `qcpp → qcir → qir68k → qr68k → ql68k` (Codeerzeugung mit
`-peephole`). Das Modul ist ein Systemmodul (Typ 12, Attribute re-entrant und
Systemzustand). Sprünge zwischen den Dateien sind 16 Bit weit; die
Reihenfolge im Makefile ist deshalb festgelegt.

## Stand

Fertig und getestet:

- Pfadtabelle mit Öffnen, Anlegen, Operation und Schließen; Backend-Register
  mit Präfix-Routing; Prüfung des Zugriffsmodus (`QErr$BMode`)
- 68k-Einstieg für alle Dienste `Q$Create` … `Q$Close` sowie `Q$Attach` und
  `Q$Detach`; Programme sehen ihre Prozess-Pfadnummern 0–31
- Gerätedeskriptor, Treiber und Dateimanager werden gelinkt und geprüft
  (Tabellenlage aus dem Modulkopf, alle Offsets gegen die Modulgröße)
- Gerätetabelle: erstes Attach ruft Treiber-Init, weitere zählen Benutzer,
  letztes Detach ruft Treiber-Term; Fehler werden vollständig zurückgenommen
- Pfade über Dateimanager (Systempfade 33–62): Pfaddeskriptor mit Optionen
  aus dem Deskriptor, Verkettung in der Pfadliste des Geräts, Weiterleitung
  aller Pfaddienste
- Emulator (68k-Kernel, beide Varianten): 59/59 Prüfpunkte, u. a. Konsole
  über einen vorhandenen SCF-Dateimanager, Lesen einer Datei von `/dd` über
  RBF, Pfade werden beim Prozessende geschlossen

Der Emulatortest läuft als erstes Programm (`sysgo`) eines Wegwerf-Bootabbilds
zusammen mit dem Testmodul (`Q9_TEST_BACKEND=1`). Das Werkzeug zum Bau des
Abbilds kommt mit dem 68k-Kernel in dieses Repository; bis dahin wird er mit
dem Kernel-Testgerüst gestartet und mit
`tests/q9ioman_68k_emutest.py <Konsolenlog>` ausgewertet.

Offene Punkte und Entwurfsfragen: [docs/status.md](docs/status.md).
