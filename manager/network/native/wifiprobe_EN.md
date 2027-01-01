# wifiprobe

Test the Wi-Fi radio without joining a network.

## Usage

```text
wifiprobe
```

## Options

| Option | Description |
|--------|-------------|
| `-?` | Display the command syntax. |

## Description

`wifiprobe` loads the radio firmware sent from the Mac over USB (`update_tool.py wifi-trial`), checks it, starts the radio and runs a passive scan. It shows only the number of access points found. No credentials are requested and nothing is written to the card.

## Examples

```text
wifiprobe
```

## See also

`wifijoin`
