# ping

Check whether the gateway or a host answers.

## Usage

```text
ping [-c count] [host]
```

## Options

| Option | Description |
|--------|-------------|
| *(none)* | Send four echo requests to the gateway. |
| `host` | Host name or dotted IPv4 address to send the echo requests to. |
| `-c count` | Number of requests, 1 to 9999. |
| `-?` | Display the command syntax. |

## Description

`ping` sends one ICMP echo request per second and shows every reply with its round-trip time. A host name is resolved by DNS first.

```text
PING example.com (192.0.2.7): 8 data bytes
16 bytes from 192.0.2.7: icmp_seq=1 ttl=57 time=14 ms
Request timeout for icmp_seq=2
16 bytes from 192.0.2.7: icmp_seq=3 ttl=57 time=12 ms
16 bytes from 192.0.2.7: icmp_seq=4 ttl=57 time=13 ms

--- 192.0.2.7 ping statistics ---
4 packets transmitted, 3 received, 25% packet loss
round-trip min/avg/max = 12/13/14 ms
```

`Request timeout` means that this request got no reply. Lost requests are not repeated silently. `Network unavailable` means that Q9 itself has no network connection at the moment. Without any reply the command returns an error.

Q9 also answers echo requests from other computers.

## Examples

```text
ping
ping 192.168.123.250
ping -c 20 example.com
```

## See also

`wifijoin`, `wifiscan`, `netstat`, `dnslookup`, `tcpcheck`
