# Q9 system images

German version: [README_de.md](README_de.md)

See the [public release proposal](RELEASE.md) for first-install media and release checks.


## Default disk

Use `/dd` in portable commands and procedures. On the standard images below,
`/dd` is an alias. Use the physical name for `ident -m` and expect `pwd` to
report the physical directory.

| Image | Default device |
|---|---|
| PC with a ready SATA installation or IDE disk | `/h0` |
| PC USB recovery without a ready SATA installation | `/r0` |
| ESP32 flash | `/f0` |
| Pi 400 SD | `/sd0` |
| ARM64 virt and RV64 DriveWire | `/dw0` |

SYSGo installs the alias on the parameter-block ports. Native image builders
take the physical name from the storage descriptor and write it into Init.
Both bindings use the same IOMan alias table. Run `alias` to list it.
A privileged shell can run `alias /play /dd/GAMES`, then `dir /play` and
`alias -d play`. Definitions last until reboot. The table is separate from
the initialized devices shown by `devs`.
A custom Init with an explicit device other than `/dd` keeps that selection.
The DriveWire server continues to export the host directory `DD`.

## Pi 400 and PC distributions

[The graphical distribution manifest](common/distribution.py) combines the
Q9-Tools command catalog for the target ABI, shared applications, window
procedures, fonts, cursors and root `startup`. The Pi build supplies its SD
bootstrap. The PC build adds storage utilities, the boot message and the
readiness marker. Both keep boot files last in the transfer.

| To add | Edit |
|---|---|
| Portable utility | `Q9-Tools/ports/common/commands.json` |
| Shared graphical program with a native entry point | the `graphical` profile in `Q9-Tools/ports/common/profiles.json` and its source in `Q9-Tools/SYSTEM` |
| Window procedure | `common/windows/w*` |
| WINMAN font | `driver/video/winman/fonts` with a unique GP group |
| Games and theme selection | `Q9-Games/game_package.py` and the catalogs in Q9-Games |

Build the [PC distribution](x86/README.md) or run `pi400.py` from Q9-Games
for the complete Pi archive. The [Pi SD updater](../../kernel/ports/arm64/pi400/native/INSTALL.md)
also supports a standalone OS build without games. The complete distributions
generate `games`, `allgames` and `gamestack` from the selected packages.
Command and procedure names must be distinct, including case variants.

Run `python3 -m unittest discover -s tools/image/tests` from the OS repository
to check the shared packaging rules. To check the installed standard tools
and the boot program inventory across builds, run

```sh
python3 tools/image/tests/command_inventory.py --x86 "$pc" --arm64 "$arm" \
    --esp32 "$esp" --riscv64 "$rv"
```

Each variable points at a build directory. Use the default ARM64 disk shell
build for this check. Omit `--riscv64` when that build is unavailable.

## Minimal 68k image

`mk_minimal_image.sh` builds a CF image that boots from own parts only: 68k kernel, init and
device descriptors (`tools/mkmod.py`, `tools/mkdesc.py`), the I/O chain (I/O manager, `rbf`,
`scf`, `pipeman`, drivers `sc68681`, `qata`, `null`), the programs of `cmds/` and the Q9-Tools
utilities built with QCC. If the bash 1.12 port is found it becomes the account and console
shell. Every file of the image is listed in `<image>.manifest`.

The Q9-Tools come from the checkout next to this repository (`../Q9-Tools`, or `Q9_TOOLS`): one
program per `SYSTEM/<tool>` with the module name and sources of its `q9makefile`. Tools with
assembler parts (`devs`, `mdir`, `mfree`, `procs`, `qid`) are left out.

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

## Distribution consistency checks

The Pi SD build, Pi game archive and PC distribution build check their
outputs against the shared catalog and desktop sources. The checks reject
missing or extra managed files, wrong command names or CPU formats, bad
module CRCs, changed procedures, fonts or cursors, and incorrect root
startup. Complete collections also validate games, themes and launchers.
Standalone SD builds do not need a game checkout.

To compare two existing collections with the same titles, run this from
Q9-OS with the matching Q9-Tools and Q9-Games checkouts.

```sh
python3 tools/image/common/verify_distribution.py \
  tools/image/x86/build/optiplex/dist ../Q9-Games/build/pi400-sierra.zip
```

Set `Q9_PEER_DISTRIBUTION` on a full build to require this comparison
automatically. For the PC builder, point it at the Pi ZIP. For the Pi archive
builder, point it at the PC `dist` directory. Omit it when building different
game selections independently. The PC check uses the managed file index
beside `dist`, so unrelated local files never enter the comparison.

The paired check compares shared procedures and resources byte for byte.
It validates each menu against the installed applications and each startup
against its platform profile. Executables have target-specific headers and
code. Pi-only utilities, optional applications and Walk icons are allowed
on the Pi. PC storage and login tools, the startup message and the readiness
marker belong to the PC. Boot files must be present and nonempty. The
separate boot tests cover loader and recovery behavior.
