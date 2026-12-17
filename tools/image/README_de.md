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

## Vollständige Abbilder (`q9tree.py`, `arm64/`)

`q9tree.py` stellt den ganzen `/dd`-Baum eines Abbilds auf dem Host zusammen, nach SDK-Regel 3: die
gemeinsamen SDK-Verzeichnisse (`Q9/SYS`, `DEFS`, `ETC`, `LIB`) und die der CPU-Familie, die
Befehle, den nativen Compiler, eine erzeugte `SYS/errmsg` (aus `include/q9errno.h`) und
Handbuchseiten `SYS/MAN/<Befehl>` (die `README.md` jedes Q9-Tools-Befehls im Abbild). Ein doppelt
geschriebener Name bricht den Bau ab; `<Baum>.manifest` listet jede Datei mit Art, Größe und Quelle.

ARM64 (QEMU `virt`, `/dd` als DHF-Host-Verzeichnis, ohne Referenzsoftware):

```sh
export Q9SDK=/pfad/zu/Q9SDK
tools/image/arm64/mk_full_image.sh                 # -> $Q9SDK/DIST/ARM64/QEMU
tools/image/arm64/test_full_image.py $Q9SDK/DIST/ARM64/QEMU
../Q9-Flux/Q9-Flux-PI400/bin/flux-q9-arm64 --root $Q9SDK/DIST/ARM64/QEMU/DD \
    --image $Q9SDK/DIST/ARM64/QEMU/q9boot.elf --memory 512M
```

Das Abbild enthält die Befehle des Ports in `/dd/CMDS`, jeden Q9-Tools-Befehl, den QCC für Q9 ARM64
baut (neue Namen in `/dd/CMDS`, QCC-Bauten der Port-Befehle in `/dd/CMDS_QCC`), den nativen
Compiler (`qcc`, seine Stufen, `qmake`, `/dd/DEFS/Q9`, `/dd/LIBS/Q9`, `/dd/SYS/qcc.conf`) und die
SYS-Daten. Der Test startet eine Kopie und prüft Befehle, SYS-Daten, Handbuchseiten, ein auf dem
Ziel übersetztes Programm und qmake.

x86 (QEMU `pc`, RBF-IDE-Platte mit 16 MiB, geschrieben von Q9-Tools `rbf` (`Q9_RBF`, sonst `rbf`
im PATH, installiert per `qmake -P ACA` in Q9-Tools/DEVELOPMENT) — klassisches
Big-Endian-RBF mit 512-Byte-Sektoren, wie `manager/rbf/rbf_common` es liest (größere Platten mit Clustern); einen
nativen Compiler für Q9 x86 gibt es noch nicht, das Abbild enthält daher die Befehle des Ports, die
Header in `/dd/DEFS/Q9` und die SYS-Daten):

```sh
tools/image/x86/mk_full_image.sh                   # -> $Q9SDK/DIST/X86/QEMU
tools/image/x86/test_full_image.py $Q9SDK/DIST/X86/QEMU
tools/image/x86/run_x86_qemu.sh $Q9SDK/DIST/X86/QEMU
```

ESP32 (4 MiB Flash, dauerhaftes RBF-Volume, geschrieben von Q9-Tools `rbf` mit `--place Q9Boot=128`,
der Bootstrom, den der Lader am Stück ab Flash 0x20000 liest; auf dem ESP32 gibt es keinen Compiler):

```sh
Q9E_CC=.../xtensa-esp32-elf-gcc tools/image/esp32/mk_full_image.sh   # -> $Q9SDK/DIST/ESP32/QEMU
Q9E_QEMU=.../qemu-system-xtensa tools/image/esp32/test_full_image.py $Q9SDK/DIST/ESP32/QEMU
```

RV64 (QEMU `virt`, `/dd` als DriveWire-RFM-Verzeichnis `RFM/DD`; mit der Homebrew-Werkzeugkette
ergänzt das Skript die freistehenden Header von Q9-Tools für `riscv64-elf-gcc`; noch kein Compiler
für Q9 RV64):

```sh
tools/image/riscv64/mk_full_image.sh               # -> $Q9SDK/DIST/RV64/QEMU
tools/image/riscv64/test_full_image.py $Q9SDK/DIST/RV64/QEMU
```

68k (Q9-Flux, CB030-Platine): Der Startcode des Platinen-ROMs bleibt, seine eingebetteten Module
werden durch die Q9-Module ersetzt (kernel, init, os9p2, ioman, Manager, Treiber, Deskriptoren,
sysgo); `/dd` ist eine CompactFlash-RBF-Platte mit 64 MiB (Q9-Tools `rbf`, klassisches RBF, 512-Byte-Sektoren) mit den Befehlen, dem nativen Compiler
und den SYS-Daten. Der Kernel wird mit QCC aus dem SDK gebaut (`Q9M_TOOLCHAIN=mw` nimmt den Referenzcompiler, dann
wird `MWOS` gebraucht). Dieselbe Modulkette kommt als `/dd/OS9Boot` auf die Platte und wird in LSN 0
als Bootdatei eingetragen (`rbf create --boot`, wie `os9gen -e`): Der Q9-Boot-Startcode lädt sie von
der CompactFlash und nimmt die ROM-Module nur, wenn die Platte keine Bootdatei hat; ein neues System
braucht also kein neues ROM. `Q9_BOOT_FILE=0` lässt die Bootdatei weg. `test_full_image.sh` prüft,
woher das System gebootet hat (`boot file from CF` oder `modules at $`; ein Microware-ROM meldet
keins von beiden).

```sh
Q9_ROM_IMAGE=../Q9-Boot/build/q9boot_cb030.bin tools/image/68k/mk_full_image.sh   # -> $Q9SDK/DIST/68K/Q9FLUX
tools/image/68k/test_full_image.sh $Q9SDK/DIST/68K/Q9FLUX
q9.exe --rom $Q9SDK/DIST/68K/Q9FLUX/q9rom.bin --cf $Q9SDK/DIST/68K/Q9FLUX/disk.img
```

`Q9_SECTOR_SIZE=256` schreibt die Platte mit 256-Byte-Sektoren und die Deskriptoren `dd`/`c0` mit
derselben Größe (qata meldet sie über `SS_VarSect`); eine solche Platte lässt sich noch nicht
einbinden (offen).

Auf 68k brauchen `mdir` und der native `qcc` den Kernel dieses Repositorys ab 13.12.2026
(`Q$GModDr`-Datensätze, `Q$CpyMem` aus dem Systemspeicher) und Q9-QCC mit der `_os_load`-Korrektur
und dem temporären Verzeichnis `build/qcc_tmp` (ein `-` beendet auf RBF einen Namen).
