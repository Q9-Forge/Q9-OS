# login

Logs a user in and starts the shell of the account.

## Usage

```text
login [name]
```

## Options

| Option | Description |
|--------|-------------|
| `name` | User name for the first try. |
| `-?` | Displays the syntax. |

## Description

`login` asks for name and password and checks both against `/dd/SYS/password`. The password does not appear on the screen. The command ends after three wrong tries.

The session then runs with the user ID of the account. `login` changes to the home directory, sets `HOME`, `USER`, `SHELL` and `PATH` and starts the program of the account. `logout` ends the session.

Without a password file `login` starts the shell right away. Once the file exists, the system asks for a login on the console and in SSH sessions. Use `passwd` to create accounts.

On the 64-bit systems the file holds password hashes only. A password in clear text is not accepted, the account is locked then.

## Examples

```text
login
login ada
```

## See also

passwd, su, tsmon, who
