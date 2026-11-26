# pipe – pipe file manager

German version: [README_de.md](README_de.md)

`pipeman` connects processes through an in-memory FIFO of 1024 bytes:

- `/pipe` opens a new anonymous pipe; the shell uses it for `a ! b`.
- `/pipe/name` joins the named pipe, or creates it (names up to 28 characters, case is ignored).
- `Q$Read` returns as soon as some data arrived, `Q$ReadLn` at the end of a line; reading an
  empty pipe without a writer returns `QErr$EOF`.
- `Q$Write` blocks until everything is in the pipe; writing to a full pipe without a reader
  returns `QErr$Write`.
- GetStat: `SS_Ready`, `SS_Size`, `SS_EOF`; SetStat: `SS_SSig` (signal on data), `SS_Relea`.

## Files

| File | Content |
|---|---|
| `pipe_68k/q9pipe.c` | the file manager in C |
| `pipe_68k/q9pipe_68k_entry.a` | module header, entry table, kernel adapters |
| `build.sh` | build with the QCC chain (module `build/pipeman`, owner 0.0) |
| `tests/run_pipe_test.sh` | emulator test: boot with this `pipeman`, login, pipelines |

## Build and test

```sh
export Q9SDK=/path/to/Q9-SDK
sh build.sh
bash tests/run_pipe_test.sh            # development kernel; "atomic" as argument
```

The test builds the 68k kernel, replaces `pipeman` in the reference boot file, boots in the
emulator and checks `echo ! grep`, `dir ! grep`, a long transfer (`dump ! count -l`) and a
three-stage pipeline. `Q9_PIPE_REFERENCE=1` runs the same test with the reference module.

## Open

- The C code reads the 68k register frame and path descriptor directly; a `pipe_common/`
  part follows when a second CPU needs the manager.
- More than one waiting reader or writer polls with a short sleep instead of being woken.
