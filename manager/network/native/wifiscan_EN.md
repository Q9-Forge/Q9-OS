# wifiscan

List the Wi-Fi networks in range, strongest first.

## Usage

```text
wifiscan
```

## Options

| Option | Description |
|--------|-------------|
| `-?` | Display the command syntax. |

## Description

`wifiscan` searches all permitted channels for a few seconds and shows every access point it finds. An existing Wi-Fi connection stays up, replies may arrive a little later during that time.

```text
  Signal   Channel  Access point       Security       Name
* -47 dBm        6  02:00:5e:10:00:01  WPA2           Example
  -71 dBm       36  02:00:5e:10:00:02  WPA2/WPA3      Example
  -88 dBm       11  02:00:5e:10:00:03  WPA2           (hidden)
3 access points, * = connected
```

| Column | Meaning |
|--------|---------|
| `*` | Q9 is connected to this access point. |
| `Signal` | Signal strength. Closer to 0 is better: up to -60 is good, below -75 weak, below -85 hardly usable. |
| `Channel` | 1 to 13 in the 2.4 GHz band, 36 and above in the 5 GHz band. |
| `Access point` | Hardware address. It tells several access points with one name apart. |
| `Security` | Protection. `open` is not encrypted, `login` needs an account on a server. Q9 can join WPA2 networks. |
| `Name` | Network name. `(hidden)` stands for networks that do not announce their name. |

The search only listens and sends nothing. A single run can therefore miss a weak network; run the command again. If the radio is still off, `wifiscan` starts it with the files in `/dd/SYS/WIFI`, which only the superuser may do. While Q9 is joining a network the command waits.

## Examples

```text
wifiscan
```

## See also

`wifijoin`, `ping`, `netstat`
