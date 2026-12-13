# image – Minimal-Image des Q9-Systems

Englische Fassung: [README.md](README.md)

`mk_minimal_image.sh` baut ein CF-Image, das nur aus eigenen Teilen bootet: 68k-Kernel,
Init-Modul und Gerätedeskriptoren (`tools/mkmod.py`, `tools/mkdesc.py`), die I/O-Kette
(I/O-Manager, `rbf`, `scf`, `pipeman`, Treiber `sc68681`, `qata`, `null`), die Programme aus
`cmds/` und die mit QCC gebauten Q9-Tools. Ist der bash-1.12-Port vorhanden, wird er Konto- und
Konsolen-Shell. Jede Datei des Images steht in `<image>.manifest`.

Die Q9-Tools kommen aus dem Checkout neben diesem Repository (`../Q9-Tools`, oder `Q9_TOOLS`):
ein Programm je `SYSTEM/<werkzeug>` mit Modulname und Quellen aus seiner `q9makefile`. Werkzeuge
mit Assembler-Teilen (`devs`, `mdir`, `mfree`, `procs`, `qid`) bleiben weg.

```sh
export Q9SDK=/pfad/zum/Q9SDK
make -C ioman module Q9_SDK=$Q9SDK          # I/O-Manager (oder Q9_IOMAN setzen)
bash tools/image/mk_minimal_image.sh /tmp/min.hda atomic
bash tools/image/tests/run_image_tests.sh atomic
```

Konten: `super` (Passwort `q9`) und `guest` (ohne Passwort).

## Tests (`tests/`)

| Test | Prüft |
|---|---|
| `login_test.exp` | Login mit und ohne Passwort, kein Passwort-Echo, falscher Name/falsches Passwort, tsmon, su |
| `bash_test.exp` | Konsolen- und Login-bash: Umgebung, Verzeichnisse, Umleitung, Pipes, Jobs, Skripte, su |
| `script_test.sh` + `.exp` | startup in Prozedurdatei-Schreibweise, q9sh-Umleitungen und Optionen, Umgebung, profile, mkdatmod, bash-Skript (Skripte aus `cmds/q9sh/tests/scripts`) |

`run_image_tests.sh` baut das Image und führt alle Tests auf Kopien davon aus.
