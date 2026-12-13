# image – minimal image of the Q9-System

German version: [README_de.md](README_de.md)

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
