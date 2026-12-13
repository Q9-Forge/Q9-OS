# Shells and startup parameters on 68K

[Deutsch](shells_de.md)

All targets use [q9sh](../q9sh/q9sh.c). The argument block, Bash support and
console selection described here apply to the [68K minimal image](../../tools/image/README.md).

- **q9sh** reads procedure files with `*` comments and `!` pipes.
- **Bash 1.12** is an optional binary module (68K port by N. Berzen, 1993, GPL).
  Set `Q9_BASH` to the module path when building the image.
  Use `Q9_BASH=none` to keep q9sh as the console shell.

## Parameter block for programs (argv block)

`Q$Fork` passes a parameter area. Plain programs (start code `q9_start` of qclib) read only the
command line up to the first NUL or CR. bash starts correctly only with the **argv block**; the
plain command-line form is broken in that port and ends at once with a stack overflow message
(it is broken the same way on other kernels). `q9_mkparam()` in `lib/q9rt/q9param.c` builds the
block; login, su, sysgo and q9sh start their children with it.

The block has an even length and ends with a long zero. Offsets are relative to the start of
the block (A5 at program start):

| Part | Content |
|---|---|
| command line | arguments, each followed by one blank, then `\0\r`; without arguments only `\r` |
| environment | `NAME=value`, separated by blanks, the last with `\0`; padded to an even address |
| program name | `$FC $00`, long word = offset of the name, name with `\0`, padding, `\r` |
| tables (long words) | room for argv[0] = 0, room for argument 1 = 0 (only if present), offsets of arguments 2..n, **0**, offsets of the environment strings, **0** (end of the block) |

The reader walks the tables backwards from the end, turns every offset into an address and
writes a NUL in front of every string (the blanks become string ends). Argument 1 is always at
offset 0 and therefore not in the table. Without arguments the long word in front of the
argv[0] room must not be 0; the closing `\r` of the name sees to that.

login and su pass `HOME`, `USER`, `SHELL` and `PATH`.

## What bash needs from the file managers

bash builds the current directory itself (`getwd`): it opens `.`, `..`, `../..` and compares
fields of the path options (`SS_Opt`). The file managers must fill them:

| Field (RBF path descriptor) | Content |
|---|---|
| `PD_FD` (`$B6`) | byte address of the file descriptor (LSN × sector size) |
| `PD_DFD` (`$BA`) | byte address of the directory's file descriptor |
| `PD_DCP` (`$BE`) for `.` | 32 (second directory entry) |
| `PD_Name` (`$E0`) | last path component |

For SCF paths, option offset `$1C` (path descriptor `$9C`, `PD_TBL`) holds the address of the
device table entry. For background jobs bash opens `/nil` as standard input; the image needs the
descriptor `nil` (SCF on the null driver).

## sysgo: which shell

sysgo (`cmds/sysgo/68k/`) checks whether the module `bash` is in memory or in the execution
directory:

- `SYS/startup` runs through bash if its first character is `#`, otherwise through q9sh (as
  standard input). An existing startup in procedure-file syntax therefore runs unchanged.
- Then the console shell starts (bash if present, else q9sh) and is restarted when it ends.

Both get the argv block with `HOME=/dd`, `USER=super`, `SHELL=bash`, `PATH=/dd/CMDS`. The
console runs as super (prompt `bash# `). From bash a procedure file is run with `q9sh file`;
bash would otherwise read it as its own script.

## q9sh

| Form | Effect |
|---|---|
| `<f`, `>f` | input; create output (`QErr$CEF` if it exists) |
| `>-f`, `>+f` | overwrite or append output |
| `>>f` (`>>-`, `>>+`) | error output |
| `>>>f`, `<>f`, `<>>>f` | output and errors; input and output; all three |
| `a ! b` | pipe |
| `setenv`, `unsetenv`, `printenv` | environment; children get it in the argv block |
| name of a text file | procedure file in a child shell (execution directory, PATH, data directory) |
| `-t`, `-x`/`-nx`, `-p`, `set` | options; `-x` (stop at the first error) is the default outside a terminal |
| `profile`, `ex`, `kill`, `w`, `wait`, `chd`, `chx` | built in |

q9sh takes its environment from its own argv block: the start code puts `argv[0]` right below
the parameter area, and q9sh searches from there for the mark `$FC $00` with the matching name.

Not done: wildcards (`*`, `?`); `#nK` and `^n` are accepted but not evaluated.

## Behaviour that is not an error

- `wait` reports `wait: Unknown error 0` after a background job, "Bad Path Number" without one.
- A background job is shown as `<pid>`.
- `BASH_VERSION` starts with blanks (`     1.12.12`).
- Without `/dd/SYS/errmsg` errors appear as "Unknown error n".

## Test scripts

See the [shell test instructions](../q9sh/tests/scripts/README.md) for
prerequisites and the command to run the 68K suite.
