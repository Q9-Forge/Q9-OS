# passwd

Changes passwords and manages user accounts.

## Usage

```text
passwd [name]
passwd -a name [group.user]
passwd -d name
```

## Options

| Option | Description |
|--------|-------------|
| *(none)* | Changes your own password. |
| `name` | Changes the password of this user (superuser only). |
| `-a name` | Adds an account with a home directory (superuser only). |
| `group.user` | User ID of the new account, by default the next free one in group 1. |
| `-d name` | Removes an account (superuser only). The files of the user stay. |
| `-?` | Displays the syntax. |

## Description

On a new system `passwd super` creates the password file `/dd/SYS/password` with the superuser. **From the next start on the console asks for a login.** Without this file the system starts with an open shell as before. SSH sessions ask for it at once, in addition to the key. Single SSH commands and `scp` need the key only and run as the superuser.

If the password of the superuser is lost, delete the file with the SSH command `del /dd/SYS/password`, or from the card on another computer.

A password needs at least 8 characters and is asked for twice. Only a hash is stored (PBKDF2 with SHA-256, 100,000 rounds, a salt of its own for every account).

Home directories are in `/c0/HOME`. This needs a formatted `/c0`, otherwise `/dd` is the home directory.

The user ID keeps the sessions apart. The file systems of the 64-bit systems do not check file permissions yet: every user who is logged in can read and change the files of the others.

## Examples

```text
passwd super
passwd -a ada
passwd
passwd -d ada
```

## See also

format, login, su, who
