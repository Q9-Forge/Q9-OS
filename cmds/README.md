# Q9 startup, shell and session programs

[Deutsch](README_de.md)

Each program has its own directory. Start with the C file named after the
program. A `68k/` subdirectory contains the implementation for the 68K ABI
where one is needed. All targets share the same shell source.

| Program | Source | Purpose |
|---|---|---|
| `sysgo` | [shared](sysgo/sysgo.c) · [68K](sysgo/68k/sysgo.c) | Runs startup and launches the console shell. |
| `q9sh` | [all targets](q9sh/q9sh.c) | Runs interactive commands and procedure files, including redirection, pipes and background jobs. |
| `tsmon` | [shared](tsmon/tsmon.c) · [68K](tsmon/68k/tsmon.c) | Waits for input on a terminal and starts `login`. |
| `login` | [32-bit](login/login.c) · [64-bit](login/native/login.c) · [68K](login/68k/login.c) | Checks `/dd/SYS/password`, sets up the session and starts the account shell. |
| `su` | [64-bit](login/native/login.c) and [68K login](login/68k/login.c) with `Q9_SU` | Starts a shell as another user. |
| `passwd` | [64-bit](passwd/passwd.c) | Changes passwords, adds and removes accounts. |

ARM64 and RV64 build `sysgo` and `q9sh`. The x86 and ESP32 builds also
include `login` and `tsmon`, the Pi 400 and x86-64 desktop builds also `su` and
`passwd`. These two store [password hashes](../lib/account/account.h) and ask for
a login on the console once `/dd/SYS/password` exists. The Pi 400 SD and x86 SATA configurations use
`/dd/startup`. The shared [sysgo](sysgo/sysgo.c) defaults to
`/dd/SYS/startup`. See [68K shell startup](docs/shells.md) for Bash selection
and the 68K argument block.

[lib/q9rt](../lib/q9rt/README.md) provides runtime and entry code.
[Kernel diagnostics](../kernel/tests/programs/) include `fault` and `probe`.
Standalone utilities come from the sibling Q9-Tools checkout. Set
`Q9_TOOLS_ROOT` to use another checkout.

## Building from the Q9-OS root

Use the target build to compile the programs and package the modules.
Run the line for the target you need.

```sh
Q9A_BOARD=pi400 Q9A_BOOT_SOURCE=sd sh kernel/ports/arm64/build.sh
sh kernel/ports/riscv64/build.sh
python3 kernel/ports/esp32/build_all.py
sh tools/image/x86/mk_x86_image.sh
```

The [68K build script](build.sh) writes to `cmds/build/` by default.
With no program names it also builds `tmode`, `xmode` and `mkdatmod` from
Q9-Tools. Set `OUT` to change the output directory.

```sh
export Q9SDK=/path/to/Q9SDK
sh cmds/build.sh
sh cmds/build.sh login su
```

## Tests

Run `sh tools/image/x86/test_x86_image.sh` for the x86 image checks,
including shell and login tests. The [68K shell tests](q9sh/tests/scripts/README.md)
run on a temporary copy of a minimal image.
