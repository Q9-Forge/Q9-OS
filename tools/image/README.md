# Q9 system images

German version: [README_de.md](README_de.md)

## Pi 400 and PC distributions

[The graphical distribution manifest](common/distribution.py) combines the
Q9-Tools command catalog for the target ABI, shared applications, window
procedures, fonts, cursors and root `startup`. The Pi build supplies its SD
bootstrap. The PC build adds storage utilities, the boot message and the
readiness marker. Both keep boot files last in the transfer.

| To add | Edit |
|---|---|
| Portable utility | `Q9-Tools/ports/common/commands.json` |
| Shared graphical program with a native entry point | `APPLICATIONS` in `common/distribution.py` and its source in `Q9-Tools/SYSTEM` |
| Window procedure | `common/windows/w*` |
| WINMAN font | `driver/video/winman/fonts` with a unique GP group |
| Games and theme selection | `Q9-Games/game_package.py` and the catalogs in Q9-Games |

Build the [PC distribution](x86/README.md) or run `pi400.py` from Q9-Games
for the complete Pi archive. The [Pi SD updater](../../kernel/ports/arm64/pi400/native/INSTALL.md)
also supports a standalone OS build without games. The complete distributions
generate `games`, `allgames` and `gamestack` from the selected packages.
Command and procedure names must be distinct, including case variants.

Run `python3 -m unittest discover -s tools/image/tests` from the OS repository
to check the shared packaging rules.

## Minimal 68k image

`mk_minimal_image.sh` builds a CF image that boots from own parts only: 68k kernel, init and
device descriptors (`tools/mkmod.py`, `tools/mkdesc.py`), the I/O chain (I/O manager, `rbf`,
`scf`, `pipeman`, drivers `sc68681`, `qata`, `null`), the programs of `cmds/` and the Q9-Tools
utilities built with QCC. If the bash 1.12 port is found it becomes the account and console
shell. Every file of the image is listed in `<image>.manifest`.

```sh
export Q9SDK=/path/to/Q9SDK
make -C ioman module Q9_SDK=$Q9SDK          # I/O manager (or set Q9_IOMAN)
bash tools/image/mk_minimal_image.sh /tmp/min.hda atomic
bash tools/image/tests/run_image_tests.sh atomic
```

Accounts: `super` (password `q9`) and `guest` (no password).

## Tests (`tests/`)

| Test | Checks |
|---|---|
| `login_test.exp` | login with and without password, no password echo, wrong name/password, tsmon, su |
| `bash_test.exp` | console and login bash: environment, directories, redirection, pipes, jobs, scripts, su |
| `script_test.sh` + `.exp` | startup in procedure-file syntax, q9sh redirection and options, environment, profile, mkdatmod, bash script (scripts from `cmds/q9sh/tests/scripts`) |

`run_image_tests.sh` builds the image and runs all tests on copies of it.
