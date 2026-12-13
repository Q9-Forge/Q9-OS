# 68K shell tests for q9sh and Bash

[Deutsch](README_de.md)

These tests require Expect, the `os9` image tool, an emulator and a
[68K minimal image](../../../../tools/image/README.md) with Bash installed.
Adjust the paths and run from the Q9-OS root.

```sh
OS9=/path/to/os9 bash tools/image/tests/script_test.sh /path/to/emulator /tmp/min.hda /tmp/q9sh.log
```

The [runner](../../../../tools/image/tests/script_test.sh) copies the image to
`/tmp/q9sh.log.img`, converts the test files to CR line endings and places
them in `/dd/SCR`. It replaces `/dd/SYS/startup` in the copy with `startup.q9sh`.
[Expect](../../../../tools/image/tests/script_test.exp) checks the output.
The runner removes the copy on exit and keeps the log.

| File | Checks |
|---|---|
| `abort`, `noabort` | stop at the first error (`-x`, default) or run on (`-nx`) |
| `topt` | `-t` echoes each line |
| `redir` | all redirection forms and a pipe |
| `chdsub`, `setp` | `chd` in a child shell stays there. With `profile` it reaches the caller |
| `envt`, `envsub`, `envleak`, `showenv.sh` | environment commands, inheritance to q9sh and bash children, no leak back |
| `coll.sh` | Bash — functions, case, loops, arguments, command substitution, here document, exit status |
| `startup.q9sh`, `stsub` | startup in procedure-file syntax, procedure file by name, background job on `/nil` |
