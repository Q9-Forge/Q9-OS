# sntp

Sets the clock from a time server.

## Usage

```text
sntp [host|enable|disable]
```

## Options

| Option | Description |
| --- | --- |
| `host` | Time server, `time.google.com` by default. |
| `enable` | Sets the clock at every start from now on. |
| `disable` | Turns this off again. |
| `-?` | Displays the syntax. |

## Description

`sntp` gets the time (UTC) from the network. If the clock is already set and differs by more than 300 seconds, `sntp` does not change it. The Pi 400 has no clock that runs without power. `enable` and `disable` change the file `/dd/startup`.

## Examples

```text
sntp
sntp 192.168.1.1
sntp enable
```

## See also

`date`, `setime`
