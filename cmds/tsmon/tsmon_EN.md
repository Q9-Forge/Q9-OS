# tsmon

Watches a terminal and starts the login there.

## Usage

```text
tsmon [-1] [device]
```

## Options

| Option | Description |
|--------|-------------|
| `device` | Terminal to watch, for example `/t0`. The default is the current one. |
| `-1` | Ends after one session. |
| `-?` | Displays the syntax. |

## Description

`tsmon` waits for the Enter key and then starts `login`. When the session ends, it waits for the next one. Start one copy in the background for every further terminal.

On the 64-bit systems `tsmon` starts on the console by itself as soon as there are user accounts. SSH sessions need no `tsmon`, the SSH service starts `login` itself.

On the Pi 400 `tsmon /t0` runs from the start on for the serial line of the USB-C connector. As long as a 64-bit system has no accounts, `tsmon` opens the first session at once instead of waiting for the Enter key.

## Examples

```text
tsmon /t0 &
```

## See also

login, passwd
