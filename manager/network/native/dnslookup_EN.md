# dnslookup

Check that a host name can be resolved.

## Usage

```text
dnslookup hostname
```

## Options

| Option | Description |
|--------|-------------|
| `-?` | Display the command syntax. |

## Description

`dnslookup` asks the DNS server received by DHCP for the address of `hostname`. It prints `DNS lookup succeeded` or `Host lookup failed`; the address itself is not shown.

## Examples

```text
dnslookup example.com
```

## See also

`ping`, `tcpcheck`
