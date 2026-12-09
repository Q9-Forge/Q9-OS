# cmds – user-state programs of the Q9-System

German version: [README_de.md](README_de.md)

Programs of the start chain and the system, built with the QCC chain and the Q9 C library only.

| Program | Source | Task |
|---|---|---|
| `sysgo` | `sysgo/sysgo.c` | first user process: runs `SYS/startup` (bash or q9sh by its first character), then the console shell, restarted when it ends |
| `q9sh` | `q9sh/q9sh.c` | shared shell for procedure files: redirection, pipes, environment, options, built-in commands |
| `tsmon` | `tsmon/tsmon.c` | waits on a terminal for a carriage return and starts `login` |
| `login` | `login/login.c` | checks name and password against `SYS/password`, sets user, priority and directories, starts the account shell |
| `su` | `login/login.c` (`Q9_SU`) | starts a shell as another user |
| `tmode` | `tmode/tmode.c` | shows or changes the options of a terminal path |
| `xmode` | `tmode/tmode.c` (`Q9_XMODE`) | the same for the device descriptor |
| `mkdatmod` | `mkdatmod/mkdatmod.c` | packs a file into a data module |

`lib/` holds the service calls for C (`q9os.h`, `q9os_68k.a`) and the builder of the argv block
(`q9param.c`). How the shells start and which parameters they get: [docs/shells.md](docs/shells.md).

## Build

```sh
export Q9SDK=/path/to/Q9SDK
sh build.sh                 # all programs to build/
sh build.sh login su        # single programs
```

Start code `q9_start.r` and `qclib.l` come from `$Q9SDK/Q9/68k/LIBS`; global C data is per
process (`-remotedata`). The programs get the owner 0.0 and an 8 KB stack.

## Checks

- All programs are byte-identical to the build of the previous repository.
- The image tools with the emulator tests for login, su, tsmon, the shells and the scripts in
  `q9sh/tests/scripts/` follow.
