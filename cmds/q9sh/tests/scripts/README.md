# q9sh test scripts

German version: [README_de.md](README_de.md)

Procedure files and bash scripts for the shell test. In the image they live in `/dd/SCR`, with
CR line ends; `startup.q9sh` replaces `SYS/startup`. Scratch files go to `/dd/TMP`.

| File | Checks |
|---|---|
| `abort`, `noabort` | stop at the first error (`-x`, default) or run on (`-nx`) |
| `topt` | `-t` echoes each line |
| `redir` | all redirection forms and a pipe |
| `chdsub`, `setp` | `chd` in a child shell stays there; with `profile` it reaches the caller |
| `envt`, `envsub`, `envleak`, `showenv.sh` | environment commands, inheritance to q9sh and bash children, no leak back |
| `coll.sh` | bash: functions, case, loops, arguments, command substitution, here document, exit status |
| `startup.q9sh`, `stsub` | startup in procedure-file syntax, procedure file by name, background job on `/nil` |

The runner that builds the image and checks the output comes with the image tools.
