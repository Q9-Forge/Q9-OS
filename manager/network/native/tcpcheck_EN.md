# tcpcheck

Check a TCP connection to a web server.

## Usage

```text
tcpcheck host
```

## Options

| Option | Description |
|--------|-------------|
| `-?` | Display the command syntax. |

## Description

`tcpcheck` resolves `host`, connects to port 80, sends an HTTP `HEAD` request and checks the start of the reply line. A reply proves that TCP works in both directions, even if the server refuses the request. It prints `TCP HTTP reply verified` or `TCP check failed`. The check uses plain HTTP and sends no credentials.

## Examples

```text
tcpcheck example.com
```

## See also

`ping`, `dnslookup`
