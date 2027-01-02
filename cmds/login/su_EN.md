# su

Starts a shell as another user.

## Usage

```text
su [name]
```

## Options

| Option | Description |
|--------|-------------|
| `name` | User name, `super` by default. |
| `-?` | Displays the syntax. |

## Description

`su` asks for the password of the account and starts its shell in the current directory. The superuser is not asked for a password. `logout` returns to the previous shell.

## Examples

```text
su
su ada
```

## See also

login, passwd, who
