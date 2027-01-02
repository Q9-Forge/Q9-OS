# q9sh

Interactive command shell and procedure file interpreter for Q9-OS.

## Synopsis

```text
q9sh [-t] [-x] [-p[=prompt]] [file]
```

## Options

| Option | Meaning |
| --- | --- |
| `-t` / `-nt` | Enable or disable echoing each executed command line |
| `-x` / `-nx` | Abort procedure files on the first non-zero exit status (non-interactive only) |
| `-p` / `-np` | Enable or disable the interactive prompt |
| `-p=<str>` | Set the default prompt string (overridden by `PROMPT`) |

## Built-in Commands

| Command | Meaning |
| --- | --- |
| `chd [dir]` / `cd [dir]` | Change the current data directory (defaults to `$HOME`) |
| `chx [dir]` | Change the current execution directory |
| `setup` (Q9 runtime) | Show console choices and available network tools. Use `setup path` or `setup simple` for the prompt and `setup delete` or `setup erase` for DEL. Use `setup -0600` to export TZOFFSET without changing the UTC clock. `setup save` creates /dd/SYS/setup.cfg for subsequent interactive shells. Use `setup reset` to remove it. RAM disks lose settings on reboot. |
| `echo [args ...]` | Print arguments to standard output |
| `set [NAME[=VAL]]` | Display all variables, or set a variable (`NAME=VAL` or `NAME VAL`) |
| `setenv NAME [VAL]` | Set an environment variable (supports `NAME=VAL` or `NAME VAL`) |
| `unset NAME` / `unsetenv NAME` | Remove an environment variable |
| `env` / `printenv` | List all environment variables |
| `history` | Display the interactive command history |
| `resize` | Query the terminal size via ANSI DSR and update `TERMROWS` and `TERMCOLS` |
| `profile <file>` | Execute a procedure file in the current shell (preserves `chd` and `set`) |
| `w` / `wait` | Wait for background child processes to finish |
| `kill <pid>` | Terminate a process by process ID |
| `ex <cmd> [args ...]` | Replace the current shell with `<cmd>` |
| `help` | Print a short summary of built-in commands |
| `ver` | Display the `q9sh` version string |
| `exit` / `logout` | Exit the shell |

## Environment Variables

| Variable | Purpose |
| --- | --- |
| `PATH` | Colon-separated (`:`) search directories for commands and procedure files |
| `PROMPT` | Prompt template string with dynamic placeholders (see below) |
| `HOME` | Default directory for `chd` / `cd` without arguments |
| `HOSTNAME` / `HOST` | Host name used by `\h`, `%h`, `$HOST`, and `$HOSTNAME` |
| `USER` | User name used by `\u` and `%u` (default `q9`) |
| `PWD` | Current working directory expanded in `PROMPT` and command arguments |
| `SHELL` | Name of the active shell (`q9sh`) |
| `TERM` | Terminal device path (default `/term`) |
| `TERMROWS` / `TERMCOLS` | Terminal height and width in characters, updated automatically via ANSI DSR or `resize` |
| `LANGUAGE` | Preferred language code for `man` (e.g. `DE`, `EN`) |
| `LANGDEFAULT` | Fallback language code for `man` (initialized to `EN` if unset) |

## Prompt Placeholders

When `PROMPT` is set, `q9sh` expands the following tokens before each prompt:

| Token | Expansion |
| --- | --- |
| `\w`, `%w`, `\p` | Full current working directory |
| `\W`, `%W` | Basename of the current working directory |
| `\h`, `%h` | Host name (`HOSTNAME`, `HOST`, or platform name) |
| `\u`, `%u` | User name (`USER`, fallback `q9`) |
| `\$`, `\\`, `%%` | Literal `$`, `\`, or `%` |
| `$VAR` | Value of environment variable `VAR` (`$PWD`, `$HOST`, `$HOSTNAME`, etc.) |

## History and Line Editing

Interactive sessions keep a ring buffer of recent commands (excluding empty lines and consecutive duplicates). Use the `history` built-in to list saved entries.

| Key | Action |
| --- | --- |
| `Up` / `Ctrl-P` | Recall previous history entry |
| `Down` / `Ctrl-N` | Recall next history entry or restore current draft |
| `Left` / `Ctrl-B` | Move cursor one character left |
| `Right` / `Ctrl-F` | Move cursor one character right |
| `Home` / `Ctrl-A` | Move cursor to start of line |
| `End` | Move cursor to end of line |
| `Backspace` | Delete character before cursor |
| `Del` / `Ctrl-D` | Delete character under cursor (or exit on empty line) |
| `Ctrl-K` | Delete from cursor to end of line |
| `Ctrl-U` | Clear the entire input line |
| `Ctrl-C` / `Ctrl-E` | Stop the running program (interrupt / quit, set with `tmode intr=` and `quit=`); at the prompt discard the input |

## Tab Completion

Pressing `Tab` completes the word before the cursor:

- In command position (first word of a line or after `;`, `|`, `!`), `q9sh` completes built-in commands, executables in the execution directory, and entries from `PATH`.
- In argument position (or when a word contains `/`), `q9sh` completes file and directory names in the target directory and appends `/` to directory matches.
- If a single match exists, it is inserted immediately; if multiple matches exist, `q9sh` expands their longest common prefix and lists all candidates.

## Syntax, Wildcards, and Redirection

- **Wildcards & variables:** Unquoted `*` and `?` expand against files in the target directory; `$VAR` expands environment variables (except in `set`/`setenv`/`unset`/`unsetenv`).
- **Command chaining:** `a ; b` runs sequentially, `a &` runs in the background (printing `+pid`), and `a | b` or `a ! b` pipes output between commands.
- In redirections, `/0`, `/1` and `/2` refer to standard input, output and error. For example, `echo warning >/2` writes to standard error.
- In a procedure, `command </1` duplicates the current output path as input for that command. Use a readable console on path 1. The shell resumes reading the script afterward. Redirections apply from left to right.
- **Redirection:** `<file` (stdin), `>file` / `>-file` / `>+file` (stdout create / overwrite / append), `>>file` (stderr), `>>>file` (stdout+stderr), `<>file` (stdin+stdout), `<>>>file` (all three).
- **Comments:** Lines starting with `*` are ignored.

## Examples

```text
set PROMPT \u@\h:\w$ 
set PATH /dd/CMDS:/dd/CMDS_QCC
set LANGUAGE DE
resize
history
man dir | more
```

At the prompt, use `command -?` for usage. The shell preserves the literal
`-?` when expanding filenames. Builtins print usage before taking action.
For a shell procedure, the shell prints its invocation and returns to the prompt.
