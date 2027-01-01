# wifijoin

Join a Wi-Fi network (Pi 400, Pi Zero, ESP32).

## Usage

```text
wifijoin [save|auto]
```

## Options

| Option | Description |
|--------|-------------|
| *(none)* | Join with the saved profile, or ask for network name and passphrase when there is none. |
| `save` | Ask for network name and passphrase, join and store the profile on the card. |
| `auto` | Join with the saved profile and the firmware files on the card, without any prompt. |
| `-?` | Display the command syntax. |

## Description

`wifijoin` loads the radio firmware, authenticates with WPA2 Personal and requests an address by DHCP. On the Pi 400 the profile is `/dd/ETC/wifi.pmk`; it holds the network name and the derived key, never the passphrase. Older cards keep it in `/dd/SYS/PI400.PMK`, which is used while the new file is missing.

Without an argument the firmware comes from the Mac over USB (`update_tool.py wifi-trial`). With no saved profile the command asks for both fields at hidden prompts; Escape cancels.

`wifijoin save` works like the plain command and then creates the profile file exclusively and reads it back for verification. An existing profile is never replaced; delete it first to enroll again.

`wifijoin auto` reads the three firmware files from `/dd/SYS/WIFI` and the saved profile. A missing file or profile fails without prompting, so it suits `/dd/startup`. Put it after commands that must run without network (such as `q9ssh daemon &`), because a failing command ends the startup script.

On the Pi 400 the network service then keeps the connection by itself. When several access points share the network name, it picks the one with the strongest signal. If the access point drops out or the gateway stops answering, it scans and joins again, first after 2 seconds, later at least every 30 seconds. This also applies when the very first join fails. Open TCP connections are lost.

**Anyone who can read the profile file can use the network.** Do not copy it into shared images or backups.

## Examples

```text
wifijoin save
wifijoin auto
ping
```

## See also

`wifiscan`, `ping`, `netstat`, `wifiprobe`
