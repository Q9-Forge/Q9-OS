# netstat

Show the network address or the network counters.

## Usage

```text
netstat [-i|-s]
```

## Options

| Option | Description |
|--------|-------------|
| *(none)*, `-s` | Show the counters of received and sent frames, drops and TCP retransmissions. |
| `-i` | Show the IPv4 address, network mask and gateway, or `Not connected`. |
| `-?` | Display the command syntax. |

## Examples

```text
netstat -i
IPv4 192.168.100.128
Mask 255.255.0.0
Gateway 192.168.0.1
netstat
Frames RX 1520 TX 873 drops 0 retransmits 2
```

## See also

`ping`, `wifijoin`
