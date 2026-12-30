# Q9 TCP/IP services design

**Status** — The Pi Zero W runs a resident IPv4 service. The ARM32 build provides experimental TCP client and server paths through SOCKMAN.

## Purpose

Define how Q9 should provide TCP/IP across ports while keeping hardware code port-specific, protocol code shared, and application I/O consistent with Q9's module and path model.

OS-9's SPF, SOCKMAN, IFMAN, NFM, and PKMAN are useful precedents, not a required Q9 module list. Q9 should preserve separate interfaces where they provide distinct value, but must not create managers just to reproduce names or add wrappers around shared code.

## Current Q9 baseline

- IOMAN routes paths to the selected file manager and device driver. It should remain protocol-agnostic.
- The shared IPv4 stack and parameter-block SOCKMAN front end are implemented. SPF, IFMAN and NFM remain proposals.
- ARM64 `dwio` and `rfm` provide remote file access over QEMU virtio-serial. They are transport-specific and do not provide Ethernet, IP, or sockets.
- The USB design already separates hardware-specific controllers from common device protocols. Networking should apply the same principle: NIC-specific frame I/O at the edge, shared protocol behavior above it.

## Architecture

```text
Applications
  ├─ SPF paths                 protocol-stack paths, when needed
  ├─ SOCKMAN socket paths/API  TCP/UDP socket semantics
  └─ NFM paths                 remote files, when needed
             │
      shared network service
      ├─ endpoint and protocol state
      ├─ packet buffers, timers, demultiplexing
      └─ common protocol implementations
             │
      network-interface contract and registry
             │
      hardware-specific interface drivers
      (Ethernet, Wi-Fi, virtual NIC, ...)
```

The shared network service owns the live protocol state. SPF and SOCKMAN, if both provided, are different Q9 I/O interfaces into that state; neither contains a second copy of TCP/IP and neither has to call the other. NFM is a filesystem service above the transport API, not part of IP. PKMAN is a terminal/SCF facility and is outside the TCP/IP core.

### Shared network service

One common implementation owns interfaces, packet queues, packet-buffer lifetime, protocol dispatch, endpoint state, and protocol timers. Its source is platform-independent. If there is only one front end, the implementation can be compiled directly into that module. If SPF, SOCKMAN, or another client must share live endpoints and interface state, compile the core once into a resident service module and have those clients call it; do not duplicate the core state in each manager.

The service must support multiple interfaces and concurrent endpoints. NIC drivers submit and receive frames through a small, versioned interface contract. That contract covers interface identity and capabilities, link state, MTU, frame transmit, receive delivery, and asynchronous completion. It must not expose device registers or DMA addresses to protocols.

The initial implementation should keep interface registration and lookup in the network service. Do not add a separate user-facing IFMAN file manager until Q9 needs an independently useful interface-management API or another subsystem needs that service separately. If that boundary becomes useful, split the registry behind the existing interface contract rather than changing protocol clients.

### Ethernet and Wi-Fi

An interface is a data link registered with the shared network service.
A machine can have zero, one or several active links. A Wi-Fi-only Zero W
can use `wlan0` without installing an Ethernet descriptor. A machine with
both `enet0` and `wlan0` can use both concurrently. A diagnostic tool may
select an interface by name. Socket creation must work without a particular
name or discovery order.

- Drivers report link state, link-layer address, MTU and capabilities.
  Wired drivers report carrier. Wireless drivers report a usable link only
  once association and any required authentication have completed.
- A station driver presents Ethernet frames to the same ARP and IP code as
  a wired driver. If a chipset needs host-side wireless framing, put that
  adaptation in shared wireless driver code. Firmware loading, bus transfers,
  interrupts and DMA stay with the controller driver.
- Keep Wi-Fi discovery, joining and leaving on a separate, privileged control
  interface. Keep wireless policy in a common client and credentials out of
  descriptors, status output and logs. Loss of association signals link down.
  IP configuration is independent of wireless association.
- Keep addresses, gateways, MTUs and neighbor entries scoped to the interface.
  Qualify neighbor lookups by attachment ID and address. Invalidate old state
  on detach or network change. A new attachment receives a fresh ID.

The first [IPv4 route selector](../../manager/network/common/route.c) takes
a stable snapshot of configured interfaces and chooses a next hop for
unicast output. It handles connected subnets and one optional on-link
gateway per interface. Longest matching prefix wins, then lowest configured
metric, then lowest attachment ID. No transport has an inherent preference.
A bound request never falls through to a different link. New unbound requests
can use a remaining link after a disconnect. Established TCP connections
retain their local address and must not silently migrate.

This helper has no runtime registration or packet I/O yet. Run
`sh manager/tests/run_shared_io_tests.sh` to exercise the shared selection
rules with synthetic links.

#### Zero W bring-up

The boot loader reads `q9boot` through SD1. At runtime `sdpi` takes over
the card through SD0 (SDHOST). Only after `/dd` mounts can the
[board driver](../../driver/network/pi_zero/wifi.c) route SD1 to the radio.
The [SDIO layer](../../driver/sdio/common/discover.c) handles card discovery
and bus transfers. The [Broadcom driver](../../driver/network/brcm/chip.c)
uses function 1 for register access. Neither the board revision nor the
SDIO vendor and device IDs alone select a firmware image.

Treat these as separate tests on the board:

1. Confirm `SDHOST: /dd mounted`, SDIO ID `02d0:a9a6` and two functions.
   Check that `ident -q /dd/q9boot` still reads the full file.
2. Read the ChipCommon revision over function 1. A timeout must leave
   the local shell and storage usable.
3. Once matching firmware and board data are available, verify firmware
   startup and a control response before attempting a scan.
4. Verify scanning, then association, then Ethernet frame exchange.
   Test IP configuration separately before attempting a network update.

On the test Zero W, step 2 returned ChipCommon `1541a9a6` (BCM43430 A1).
Step 3 passed on that board with a firmware-ready mailbox of `00040008`.
The driver also received a matching version response and acknowledgments
for the CLM regulatory data over function 2. The first passive scan on
the Zero W completed with 18 distinct access points. The
[scan event parser](../../driver/network/brcm/scan.c) consumes BDC events
from the SDPCM event channel. It checks the scan identifier and record
bounds before accepting observations. Scan results do not mark a link
up. The optional Zero W startup test uses the firmware supplicant for
WPA2-Personal and requires successful association, link and key events.
The driver delivers Ethernet frames through Q9D_READ and Q9D_WRITE.
The [shared IPv4 service](../../manager/network/common/service.c) runs
a bounded DHCP exchange, resolves the local gateway with ARP and checks an
ICMP echo reply. A serial RAM boot on the physical Zero W confirmed WPA2
authentication, a DHCP ACK with a 24-hour lease, gateway ARP resolution
and a 12 ms gateway echo reply before the shell started. That first diagnostic ran synchronously at startup.

### Resident gateway test

On ARM32, the [netip module](../../manager/network/common/module.c)
owns the protocol state. The kernel loads it and the radio driver from
[`/dd/MODULES`](../../kernel/ports/arm32/README.md#networking-outside-q9boot)
through the ordinary Q9 file loader after IOMAN initialization. The shell
finds `ping` and `netcheck` in `/dd/CMDS`. These files can be replaced
independently of the bootfile while their interfaces remain compatible.

The [parameter-block binding](../../manager/network/paramblock/net.c)
attempts DHCP before starting a 16 KiB-stack system task.
The task owns the interface, polls up to eight frames per tick, answers
ARP from on-link peers and tracks the lease using elapsed seconds. It
requests renewal at T1 and broadcasts at T2 if needed. Expiry, a DHCP
NAK or persistent driver failure takes the interface offline. The task
discards pending requests and retries DHCP, requesting driver reassociation
if the link is down. Only the opt-in SD profile supplies a reusable key. The binding currently targets a single core
and one interface. A guest gateway that drops ICMP need not be offline.

The optional user service `Q9_SVC_Q9_PING` uses an inline ticket and
result block. The `ping` command submits a request and sleeps between
status checks. It never receives the driver's address or a credential.
The task resolves the next hop on each request, makes up to three attempts
per phase and verifies echo contents. Only one request may be active.
Without arguments `ping` still uses the gateway call. With a name or
IPv4 address it uses the shared resolver and the new `Q9_ECHO_HOST`
query. The IP destination and source checks use the target, while ARP
resolves the next hop selected by the route table. This requires a matching
kernel binding and netip. User programs never construct raw ICMP packets.
On the physical Zero W, two separate shell invocations each received a
gateway reply in 10 ms after a serial RAM boot. The later
[opt-in SD profile](bench-profile.md) also passed the gateway test on the
physical board after power-up and a shell reboot. The default build
ignores this profile.

### Simulated transport coverage

The service runs one short query alongside up to four persistent client
streams. Next-hop resolution is serialized per interface. It resolves
the selected next hop with ARP and verifies the return endpoints. The
shared APIs are available to parameter-block applications via the
experimental [q9_query wrapper](../../lib/q9rt/q9query.h). The original
gateway ping retains its existing call. These diagnostics do not implement
the separate SOCKMAN socket interface.

* `q9_net_udp_query` retries an idempotent IPv4 request up to three times.
  It accepts checksummed replies up to 452 bytes. This fits the current
  driver's short-frame transmit path. Tests cover every size from zero
  through 452, both direct and routed.
* `q9_dns_start` and `q9_dns_finish` use up to three distinct IPv4 DNS
  servers from DHCP option 6, in order. A timeout, unusable response or
  server failure advances to the next configured server. NXDOMAIN and
  valid empty answers end the lookup. No public fallback is added.
  The worker polls until completion, including across follow-up questions.
  Each exchange uses a fresh port and transaction ID. Only the resolver
  accepts UDP replies up to 512 bytes. The public UDP limit stays at 452.
* The resolver follows up to eight CNAME links in the answer section.
  It can resolve a chain in one packet regardless of answer order or
  ask again for the canonical name. It rejects loops and unrelated
  addresses. Eight positive results are cached by normalized original
  name until the shortest TTL in the chain expires, capped at one hour.
  A zero TTL bypasses storage. The cache uses monotonic time and is
  cleared on reconnect, route changes or a changed DNS server list.
* `q9_net_tcp_query` uses a reserved slot in the same TCP engine for
  one request and a FIN-delimited reply of at most 440 bytes each.
  The existing `netcheck` protocol and module ABI 1 remain available.
* The simulated lease test advances 90 days over 4,320 renewals and pings.
  It exercises timer and sequence wrap. It does not measure real hardware
  uptime or prove that the connected DHCP server will renew.

### Persistent TCP clients

The [shared stream engine](../../manager/network/common/tcp.c) runs in
`netip`. Every service step advances retransmission and close timers for
all connections, even with a query or DHCP renewal in progress. There
are four client slots, each with 1,760 bytes of receive space and 1,760
bytes of transmit space. A full receive ring advertises a zero window.
Reads reopen it. A sender probes a closed window and accepts partial
acknowledgments. The sender initially permits two segments outstanding,
bounded by the peer's advertised window and local ring capacity. Slow
start grows the window by at most one MSS per advancing ACK. Congestion
avoidance adds one MSS per window acknowledged. Three duplicate ACKs
trigger fast retransmission. A timeout reduces the window to one MSS.
Each segment respects the peer MSS and the network driver's MTU. The
short-frame radio allows 440 bytes of TCP payload. Ethernet can use
1,460 bytes with an MTU of 1,500. A missing MTU operation selects the
short-frame limit.

A driver can report its preferred receive burst in frames through
`Q9D_NET_RX_BURST`. For a positive hint, the advertised stream window
is bounded by the hint times the interface's local MSS and the space
left in the ring. Unsupported or zero hints keep the full window.
A read triggers a window update only when it increases advertised space.
The Zero's polled SDIO driver requests one frame, so the sender can
advance by up to 440 bytes per ACK while the application still has the
full receive ring. This setting applies to each connection separately.

Each stream tracks reordered bytes in the existing
receive ring with a 220-byte bitmap. It acknowledges the first gap and
releases contiguous data as soon as the missing bytes arrive. Duplicate
bytes cannot overwrite buffered data. A FIN beyond a gap waits for the
preceding bytes. The bounded query interface still requires retransmission
of data beyond a gap.

The retransmission timer uses smoothed round-trip time and variation,
with a one-second floor, exponential backoff and a 60-second ceiling.
Retransmitted data produces no timing sample. A normal flight gets two
retries. Persist probes can continue while the peer has no receive room.
Applications should impose their own deadline. A released connection
in TIME_WAIT retains a compact record for 120 seconds to handle a repeated
FIN. There are 128 such records, checked once per second. If full, a stream slot retains its own
record until expiry or until a record becomes available.

The [Q9 runtime wrappers](../../lib/q9rt/q9stream.h) use the existing
`Q9_QUERY` service and a separate mailbox per endpoint. Each call waits
for the worker to handle a local request. No caller buffer survives the
call. Network progress is asynchronous.

1. Call `q9_conn_open(address, port)` with a numeric IPv4 value and host
   port number. Keep the positive handle. Retry `-Q9_ERR_EAGAIN` after
   yielding if another request is resolving its next hop.
2. Wait for `q9_conn_status(h)` to return 1. Zero means connecting.
3. Use `q9_conn_send(h, data, n)` and `q9_conn_recv(h, data, n)`. Advance
   by the actual count. The inline parameter block limits each transfer
   to 452 bytes. A send reports bytes queued locally. A receive with
   positive capacity returns zero at orderly EOF. Yield and retry on
   `-Q9_ERR_EAGAIN`. Read while sending to avoid filling both peers' queues.
4. `q9_conn_shutdown(h)` drains the send queue and half-closes. Continue
   receiving through EOF. Call `q9_conn_release(h)` on every exit path.
   Releasing an unfinished stream may reset it. The worker also reclaims
   abandoned handles when the owner exits. It checks the process ID and
   the allocation generation of the process descriptor.

These operations require a base with the extended parameter-block
binding and a `netip` supporting stream ABI 2. Only the binding, mailbox
and process identity checks live in the base. Future compatible protocol
changes can be deployed by replacing `/dd/MODULES/netip` alone.

The ticket interface supports outgoing IPv4 connections. The same engine
serves incoming and outgoing socket paths. It remains experimental with
predictable initial sequence numbers and no selective acknowledgments.

**Test coverage**

* `sh manager/tests/run_shared_io_tests.sh` exercises small peer windows,
  delayed and partial ACKs, persist probes, sequence rollover, stale
  handles, resets, retransmission and simultaneous connections. The
  reorder test delivers 64 windows of four segments each in reverse
  order, then checks all 112,640 bytes without retransmission. With
  libslirp 4.9 or later available via pkg-config, the suite also runs
  two 65,539-byte binary echoes through a virtual Ethernet interface
  and a loopback-only listener while dropping one data segment. Two
  native clients also connect to a Q9 listener via a loopback forward,
  then continue after the listener is closed.
* `python3 kernel/ports/arm32/test_wifi_sd.py` boots a synthetic FAT
  volume in QEMU, launches a test-only Q9 application repeatedly, and
  verifies process cleanup, stale handles, a 4,096-byte echo and EOF.
  The application and simulated peer are excluded from normal images.
  The guest also exercises path duplication, last close, rebind, invalid
  status arguments and active connect through SOCKMAN. Two simulated
  clients each receive their 389 bytes through the echo command.
* The physical Zero W passed the [Mac echo check](../../tools/image/test_tcp_echo.py)
  after the serial updater verified a 469,984-byte RAM packet. Both TCP
  streams were open before either sent its final payload. The Mac verified
  4,099 and 8,193 random bytes respectively and received EOF on both.
  This test left the installed SD base and networking files unchanged.

### SOCKMAN and incoming connections

The driverless [sock descriptor](../../tools/image/common/desc_sock.S)
selects [sockman](../../manager/network/paramblock/sockman.c). Each open
creates one system path. A duplicate or inherited path shares the endpoint.
The manager queues cleanup on last close. The resident worker performs
driver I/O and drains closes. Operations that would wait for a packet
return `-Q9_ERR_EAGAIN`. The current single-core binding serializes local
state changes with the worker and validates status buffers. IOMAN contains
no socket dispatch logic.

The [runtime](../../lib/q9rt/q9socket.h) opens `/sock` in update mode and
uses [version 1 status records](../../include/q9sock.h). Records are 32
bytes with multibyte values in network order. SetStat configures stream
or interface-control mode once. A stream can connect directly or bind
and listen. Bind takes the interface IPv4 address or zero and a port
from 1024 through 49151. The upper range is reserved for outgoing clients.
An optional paired filter restricts the remote IPv4 source to the address
provided in the serial boot window. No listener runs at startup.

`q9_accept(listener)` opens a fresh stream and passes the caller-local
listener number to SetStat on that path. The manager uses the local
GetPD report to identify the listener. A successful accept transfers one
established stream to the new path. A failed accept closes the temporary
path. Use ordinary binary `q9_read` and `q9_write` with short counts.
Peer EOF maps to `-Q9_ERR_EOF`. `q9_shutdown` drains writes and sends FIN.
GetStat `Q9_SS_ENDPOINT` returns addresses, ports, connection status and
the finished flag. Close an unfinished path to abandon the stream.

Two listeners share four stream slots with active clients. The requested
backlog (1–4) includes half-open connections. A duplicate SYN resends
the original SYN-ACK. A valid final ACK can carry data. Accept returns
established connections in handshake completion order. Unaccepted idle
connections expire after 30 seconds. Closing a listener discards its
unaccepted queue and leaves accepted paths usable.

The build uses the original Q9-Tools `NETWORK/ifconfig` and
`NETWORK/netstat` sources with a [read-only compatibility layer](../../lib/q9rt/paramblock/net_tools.c).
`enet0` is the logical interface name expected by the tools, including
on Wi-Fi. The effective IPv4 transmit MTU is 480 bytes. The route listing
shows the connected subnet and optional default gateway. This subset
does not supply general BSD datagram sockets. The paired echo program
uses Q9 paths directly. See the [RAM test procedure](../../kernel/ports/arm32/README.md#test-tcp-sockets-in-ram).

### Network statistics and recovery

Run `netstat -s` to read address-free counters. The Q9-Tools command
uses `getnetstats` when the runtime provides it. SOCKMAN accepts
`Q9_SS_NETSTATS` on a control socket and returns a versioned 32-byte
snapshot. A second read, `Q9_SS_TCPSTATS`, breaks retries down into
SYN, data and FIN timeouts, replies to duplicate SYNs or FINs, and
fast recovery. Persist probes are counted separately. The two samples
can differ slightly when packets arrive between reads. NETIP owns the counters. Existing socket status codes and the
kernel's validated status buffer size stay unchanged.

| Field | Meaning |
| --- | --- |
| Frames | Driver frames received and successfully submitted since NETIP started |
| Bytes/sec | Frame bytes including link headers over the last completed sample of at least one second |
| TCP, UDP | Occupied TCP stream slots and bound UDP paths |
| TIME_WAIT | Compact records for recently closed connections |
| TCP retransmits | Retransmission attempts, including handshake and close retries, excluding persist probes |
| Drops | Driver I/O failures, invalid TCP lengths or checksums, full UDP queues and passive TCP capacity refusals |
| Recoveries | Successful DHCP acquisitions after the first lease, excluding normal renewals |

Totals wrap at 32 bits and survive media recovery. Drops count local
events visible to the stack. They cannot measure all losses on the wire.
A driver that reports a connected link at startup gets a periodic status
check even during idle periods. On link loss or a changed renewal address,
netd reacquires a lease and retires the old endpoints. Applications must
reconnect. The SSH supervisor reopens its listener automatically.

Run the following test on an idle, paired board with a writable
`/dd/scripts`. It copies random bytes both ways, checks the contents,
removes the disposable file, runs simultaneous commands and checks ping.
Reported KiB/s includes SSH negotiation and file I/O. The optional
`--block 4096` selects smaller SFTP requests for comparison.

```sh
python3 tools/image/tests/ssh_stress.py --discover "$NIC" --kib 256 --rounds 2 --pairs 8
```

### BSD TCP and HTTP

For parameter-block applications, add `lib/q9rt/paramblock/SPF/BSD` to
the header search path and link `lib/q9rt/paramblock/sockets.c` and
`resolver.c` with q9rt. The existing SPF include paths also work. See
[the guest example](../../manager/network/tests/bsd_program.c). No board
registers or radio operations are exposed in the C API.

- `socket(AF_INET, SOCK_STREAM, 0)`, `connect`, `bind`, `listen`, `accept`,
  `send`, `recv`, `shutdown(fd, SHUT_WR)` and `close` use ordinary Q9 paths.
  Listen ports range from 1024 through 49151. Handle partial transfers.
  A receive result of zero indicates EOF. Use write shutdown to drain
  queued output before closing. Failures return -1 and set Q9 errno.
- `socket(AF_INET, SOCK_DGRAM, 0)` supports IPv4 unicast with `sendto`,
  `recvfrom`, optional `bind` and `select`. An explicit bind accepts the
  local address or INADDR_ANY and ports 1024 through 49151, or zero for
  automatic allocation. The first successful send also binds an unused
  port if needed. Four paths can each queue two datagrams up to 452 bytes.
  Full queues drop new arrivals. A short read discards the remainder of
  that datagram. A zero-length datagram is valid. Connected UDP and
  multicast are unsupported. Bind INADDR_BROADCAST explicitly to receive
  limited broadcasts from the local subnet only. An ordinary INADDR_ANY
  bind continues to receive unicast traffic only. Send success indicates local acceptance.
  The application must handle packet loss. `netcheck HOST` exercises this
  API before testing the TCP peer and the image checksum.
- `select` polls socket paths using `Q9_SS_POLL`. Listener readability
  means that accept can take a connection. Stream readability includes
  EOF. Exceptional readiness reports a failed stream. The timeout uses
  Q9 clock ticks. `MSG_DONTWAIT` enables per-call nonblocking transfers.
- `gethostbyname` accepts dotted IPv4 or asks netd for one IPv4 address.
  The shared resolver handles aliases and caching. The next lookup
  replaces the static result. IPv6, search lists and TCP fallback for
  truncated DNS replies remain unsupported.
- `wget [-O newfile] http://host[:port]/path` streams a 200 response to
  an exclusively created file. `-O -` writes to standard output. It reads
  content lengths, simple chunked bodies and close-delimited responses.
  Header fields and trailers share a 16 KiB budget. Long values for
  unrelated fields are streamed past. Framing fields must fit 1,023 bytes.
  Redirects, compression and chunk extensions are unsupported.
  An optional wolfSSL build adds `https://` with TLS 1.2 and 1.3, SNI,
  hostname and certificate verification. It requires a working entropy
  device and UTC clock. See the [Zero build instructions](../../kernel/ports/arm32/README.md#verified-https).
  HTTP does not authenticate the source. Use SSH for system updates.
  Failed downloads attempt to remove the partial file.

### Programs of the 64-bit systems

`tools/q9build/net_tools.py` lists the TCP and UDP programs that ARM64 and
x86-64 share: host, ifconfig, proto, service, sntp, tcprecv, tcpsend,
telnet, tftp, wget and the AI console q9ai. They use the BSD socket library
of `lib/q9rt/paramblock` on the native `/sock` and `/net` devices.
`lib/q9rt/native/net` adds the parts that differ: the clock, name lookups
and the fixed service and protocol tables.

The x86-64 disk profile builds them into the image. For the Pi 400 run
`kernel/ports/arm64/build_net_tools.py --out BUILD --tools Q9-Tools` after
`build.sh` and copy the modules to `/dd/CMDS`. Check them in QEMU with
`test_net_tools.py`, `test_q9ai.py` and `test_system_tools.py` in
`kernel/ports/x86_64`, each with the build directory as its argument.

Datagrams are limited to 452 bytes and there is no broadcast or multicast.
For this reason beam, bootptest, bootpwait, msend and mrecv are not
included. tftp asks for blocks of 448 bytes.

### Synchronize UTC with SNTP

Run `sntp` as the system user for one IPv4 time sample from
`time.google.com`, or `sntp HOST` to use a local server for one request.
The command uses the shared BSD resolver and UDP socket API on port 123.
The server must reply within three seconds of sending the request.
DNS resolution runs before this timeout. A successful sample sets UTC
through the privileged Q9 time service, which also writes the RTC on
ports that have one. Run `date` to check the result.

`sntp enable` appends the CR-terminated line `sntp &` to `/dd/startup`.
`sntp disable` removes that exact line. The command verifies the staged
and published script and saves the previous version as `startup.old`.
The startup editor accepts CR-terminated scripts up to 16 KiB including
the added line. The background command exits after one attempt. If it
fails or the network was unavailable at boot, run `sntp` again.

SNTP is unauthenticated. The client checks source address and port,
version, mode, leap status, stratum, echoed request timestamp, server
processing time and timestamp order. It uses server transmit time plus
half the estimated network delay, rounded to whole seconds. It accepts
2024 through 2099, including the 2036 NTP rollover. When the current
clock already reads 2024 or later, it refuses corrections over five
minutes. A false time during initial setup can affect TLS certificate
validation. Use a trusted network and verify UTC independently when
needed. This is a boot-time clock setting, with no periodic drift control.

### Paired terminal service

[PKMAN](../../manager/pkman/paramblock/pkman.c) manages the binary
controller path and [pkdvr](../../driver/scf/pkdvr/pkdvr.c) connects
the other end to the existing SCF line discipline. IOMan already shares
logical-unit storage for descriptors specifying the same driver, port
and unit. Each pair has two 4 KiB queues. The master owner opens the
terminal once. Dup and fork retain that SCF path. The driver reports an
80×24 grid through GetStat so a cursor-position probe cannot consume the
first character. Last close on either side signals EOF to the other.
The [fork helper](../../lib/q9rt/q9pty.h) passes only three terminal
paths to a new `q9sh`. The shell never inherits the TCP controller.

The [lab server](../../manager/network/paramblock/q9term.c) uses the
existing SOCKMAN paths. It binds TCP 19010 only when run locally and
accepts the serial-paired IPv4 source. The [Mac client](../../tools/image/q9term.py)
generates a random 32-byte key for each RAM run. The dedicated serial
`term` operation transfers that key separately from module digests.
Only the resident server module may claim it, once. The Mac transfers
socket descriptors, key and counters to each window over a local Unix
socket in a private temporary directory. The key is absent from the SD
profile, update packet, terminal launch commands and files. The two
clients share one trust domain. Q9 does not isolate these shells as
different user accounts.

Each record consists of a channel byte (slot 0 or 1 with bit 7 set for
server output), a kind byte (open, data or close), a 32-bit sequence and
a 16-bit length in network order, up to 400 payload bytes and a 32-byte
HMAC-SHA-256 tag covering the entire header and payload. Each direction
starts at sequence zero. The server must authenticate the opening record
before starting a shell. Bad tags, unexpected counters or reused slots
cannot start another session. This provides integrity and authentication
on a trusted test network. It provides no confidentiality, user account
authentication or general SSH or Telnet compatibility.

Run `sh manager/tests/run_shared_io_tests.sh` for the independent HMAC
vector and rejection cases, `python3 tools/image/tests/test_terminal.py`
for fragmented records and descriptor transfer, and the ARM32 Wi-Fi SD
test for duplicate-open rejection, two local shells, the bad-tag case,
two signed sessions and refusal to reuse the credential. See the
[Zero procedure](../../kernel/ports/arm32/README.md#paired-shell-demo).

On the physical Zero W, a 484,328-byte RAM update passed the serial
checksum and reboot handshake. The Mac verified distinct `echo` results
from two simultaneously running Q9 shells before handing each live
connection to its own Terminal window. No SD installation was performed.

### Simulated image staging

Set `Q9_TEST_ZERO_PACKET` to a locally built `system.q9u` when running
`sh manager/tests/run_shared_io_tests.sh`. The optional test uses a
memory-only peer. It fetches the package header and up to 448 payload
bytes per request, checks the returned offset and size, and uses the
shared RAM updater's target and CRC checks. The test compares the entire
payload with the original, drops a response, and injects incorrect
offsets, truncation, silence and corruption. It opens no network sockets
and cannot install or execute the staged image.

### Module installation

The [Zero module installer](../../kernel/ports/arm32/README.md#install-one-networking-module-over-wi-fi)
uses the same range requests as netcheck. The optional Q9_MODULE_DIGEST
operation returns a SHA-256 digest and peer address from a physical serial
pairing for this boot. No packet can set that digest. Only a local
`netget` invocation by the system user initiates a replacement.

On the physical Zero W, a serial RAM bootstrap provided the installer.
It fetched a 10,928-byte `netip` edition 2 over Wi-Fi, replacing edition 1
on the SD card. The test changed only the edition and integrity fields.
After normal SD reboot, `ident -m netip` showed edition 2 with good parity
and CRC, and `ping` received a gateway reply. The initial installer ran from RAM.

After one-time setup, the Zero booted from SD and accepted the edition 2
digest over serial without a RAM image. The standalone `/dd/CMDS/netget`
reported `Already installed` for `netip`. This verified the persistent
command and pairing path. The matching digest skipped download and
replacement. Future updates still need serial pairing at boot.

### Running the read-only check

On the physical Zero W, the paired RAM build received UDP and TCP replies,
then fetched a 418,632-byte payload in UDP ranges and verified its CRC32.
The Mac had two interfaces on the same subnet. Binding both sockets to the
selected interface succeeded after address-only binding timed out.

For that configuration use `--interface INTERFACE` on macOS. The tool
selects the interface address and pins both sockets with IP_BOUND_IF.
To avoid typing a host address on the Zero, build with `Q9_NETCHECK_SERIAL=1`,
the SD profile and a configured USB serial adapter. Start
`python3 tools/image/netcheck_peer.py IMAGE --interface INTERFACE --port DEVICE`
on the confirmed Zero cable before boot. This option sends a pairing request
in the early serial update window. Use a matching build with protocol version 2.
Wait for the peer to become active and run `netcheck` with no arguments.
The addresses last for the current session. The test peer never installs the image.


The optional `Q9_SVC_Q9_QUERY` diagnostic at 0xF5 accepts one 488-byte
caller-owned block. The network task retains a copy of up to 452 request
bytes. Only the submitting process may collect that ticket. A busy or
superseded ticket returns EAGAIN. Use it for test data only. It has no
confidentiality, peer authentication or guaranteed delivery.

1. Build the Zero kernel and select its `system.q9u` image. Test the Mac
   peer on loopback with `python3 tools/image/tests/test_netcheck_peer.py IMAGE`.
2. On an isolated trusted LAN, run `python3 tools/image/netcheck_peer.py IMAGE`
   on the Mac. Enter the local interface and allowed Zero IPv4 addresses
   at the hidden prompts. The peer serves the selected package in memory
   for five minutes on TCP and UDP port 9000. The address filter does not
   authenticate clients. Use only a shareable, credential-free package.
3. At the shell of a build with the new command, run
   `netcheck HOST` using a numeric IPv4 address or a name resolving to an
   IPv4 address. The argument is visible on the console. Do not include
   secrets or record the session. The command checks UDP and TCP, then
   requests image ranges and computes CRC32 incrementally. It discards
   each range. No command in this test installs, writes or executes an image.
4. `python3 kernel/ports/arm32/test_wifi_sd.py` runs the command in QEMU
   with a simulated peer and disposable media. It also tests a corrupted
   image and verifies that subsequent pings still work.

Physical transport testing remains pending. A deployable updater needs
an authenticated image, anti-replay policy and an explicit handoff after
verification. CRC32 alone cannot authorize execution. Retain the serial
recovery path. Disk installation is a separate operation.

### Application-facing managers

**SPF** is the path-oriented protocol-stack interface. A path selects or creates an endpoint and its protocol composition; ordinary path operations carry data, while file-manager-specific services configure protocol parameters. SPF is the natural place for explicitly stacked or streaming protocols. It is not itself the TCP/IP implementation.

**SOCKMAN** is appropriate when Q9 applications need socket semantics: local and peer addresses, bind, connect, listen, accept, datagram boundaries, shutdown, and socket options. These operations do not fit plain sequential read/write alone, so SOCKMAN should have a documented path and I/O-service ABI rather than hiding socket behavior in ad hoc calls.

SPF and SOCKMAN should share endpoint, transport, and packet state through the network service. Implement only the front end needed by the first Q9 applications; add the other when an actual application needs its distinct semantics. Do not make two managers merely to mirror OS-9.

**NFM** is deferred. If Q9 needs remote file access, define its remote filesystem protocol and security model separately, then have NFM consume the shared transport service. Do not bake remote files into TCP/IP or make local RBF/FAT managers network-aware.

**PKMAN** provides local pseudo-terminal pairs independently of networking. The paired console program connects those pairs to socket paths.

### Protocol and hardware boundaries

The initial common protocol scope is Ethernet framing, ARP, IPv4, ICMPv4, UDP, and TCP. DHCP and DNS client support can follow as separate clients/services. IPv6, routing, bridging, VLANs, multicast extensions, and specialized protocols are later work driven by concrete use cases.

Protocol code may have internal modules and clear interfaces, but should not become separately loadable Q9 modules until runtime protocol selection, independent replacement, or memory-saving configuration requires that. A source-level split is enough when it improves ownership without creating another runtime ABI.

Hardware drivers own MMIO, interrupts, DMA, descriptor rings, link-specific control, and device reset. They deliver and transmit frames through the network-interface contract. Ethernet/Wi-Fi drivers must not implement TCP, sockets, DNS, or remote files. Conversely, the common network service must not contain port addresses or controller register logic.

## Resource and concurrency rules

- Use a bounded packet-buffer pool with explicit ownership and size limits. Keep DMA-safe allocation in the hardware driver; protocols exchange packet buffers through the interface contract.
- Receive interrupts acknowledge hardware and queue work only. Parsing, endpoint wakeups, and application delivery run in scheduled context.
- Timers use a monotonic clock supplied by the port. TCP retransmission and delayed work must not busy-wait.
- A blocked socket or network path must not hold a global IOMAN path lock while waiting for a frame or peer response.
- Interface removal or link loss invalidates affected endpoints in a defined way and wakes blocked paths with a stable Q9 error.
- Validate packet lengths and protocol offsets before access; cap reassembly, queues, connections, and per-process endpoint counts.

## Portability and module placement

Put shared protocol code and ABI-neutral packet structures under a network-common source directory, not `kernel/core`; TCP/IP is a system service, not kernel functionality. Keep each NIC implementation beside its hardware-specific drivers. Each port supplies only the required low-level interface operations, clock, synchronization, and memory/DMA support.

The first target should exercise the same shared network service on both a QEMU virtual NIC and one physical NIC. A port-specific service copy is not acceptable when the protocol behavior is the same. Existing x86 device-type constants must not be treated as the new cross-port ABI; define and version the network service and endpoint contracts explicitly.

## Delivery phases

1. Specify the network-interface, packet-buffer, endpoint, error, and timer contracts. Select the first Q9 application workload and therefore the first public I/O front end.
2. Implement one interface driver plus common Ethernet, ARP, IPv4, and ICMPv4; verify frame exchange and interface lifecycle.
3. Add UDP and TCP with timers, bounded state, and a documented endpoint API. Add SOCKMAN if socket applications are the first workload; add SPF when stacked path semantics are needed.
4. Port the same service sources to a second hardware profile and verify there is no duplicated protocol implementation.
5. Add DNS/DHCP clients, NFM, PKMAN, or IPv6 only as their consumers and compatibility requirements are selected.

## Original implementation proposal

### Start with the tools already in Q9-Tools

Use SOCKMAN first. The existing `NETWORK/ifconfig` opens a datagram socket
and queries `enet0` by default. It asks for the IPv4 address, flags and MTU.
`NETWORK/beam` sends numbered UDP datagrams. These two programs give us
observable milestones before TCP or DNS. Their existing build depends on
SPF/BSD headers and socket and NetDB libraries. Inventory those interfaces
before assigning any new service numbers. Compiling the tools alone does
not establish that native Q9 provides those services.

| Component | Responsibility in the first build |
| --- | --- |
| Shared C runtime | Map the existing socket, ioctl, sendto, recvfrom and close calls onto Q9 paths. Parse numeric IPv4 addresses locally so the first tests can run without a name server. |
| Proposed `/sock` descriptor and `sockman` file manager | Open an endpoint, validate requests, implement path operations and report Q9 errors. |
| Shared network service | Own interface registration, routes, ARP entries, queues, timers and endpoint state. Keep one instance across all opens and NICs. |
| NIC driver | Discover its controller, handle DMA and interrupts, report link changes and exchange frames. |

The descriptor names the manager through normal device attachment. Use a
single service binding for the socket device. The service selects a registered
interface by route or explicit binding. `enet0` is an interface name inside
the service. Opening a second socket must never initialize a second stack.
IOMan only resolves descriptors, forwards path operations and manages path
references. Keep NIC names, protocol selection and socket state out of IOMan.

### Path and data contracts

1. Open a fresh system path for each socket. Configure family, type and protocol
   once with SetStat. If configuration fails, the C wrapper closes the path
   before returning the error. Dup and fork retain the same endpoint using
   the [shared path rules](../../ioman/core/paths.h). Last close cancels
   pending work and releases the binding after outstanding references drain.
2. Use GetStat for interface information, local and peer addresses, readiness
   and pending errors. Use SetStat for binding, peer selection and options.
   Connected UDP reads consume one datagram. A short buffer discards the
   excess and reports truncation. A zero-length datagram is valid data.
   A write either queues one complete datagram or fails. For unconnected
   send and receive, carry the peer address and payload together in one
   request so users of a duplicated path cannot race on the current peer.
3. Define one public request layout with a version, byte size and fixed-width
   fields. Keep IPv4 addresses and ports in network byte order. Use bounded
   offsets within the request for variable data. Validate every range and
   copy into owned storage before waiting. Test identical byte fixtures on
   32-bit and 64-bit builds. Reserve operation numbers only after checking
   existing runtime definitions and GetStat/SetStat marshalling on both ABIs.
4. Start with static IPv4, a connected subnet, Ethernet, ARP, ICMP echo
   replies and unicast UDP. Reject oversized sends before queuing. Count
   and discard unsupported fragments. Keep raw sockets disabled initially.
   Test echo from the peer because the current Q9-Tools ping opens a raw
   ICMP socket and lacks a bounded receive timeout.

### Interface lifetime and scheduling

Use a versioned driver contract with start, stop, transmit and receive
polling operations plus link and completion notifications. Each attachment
gets an interface ID and generation. A receive interrupt queues work for
scheduled execution. The first driver copies received bytes into a bounded
service pool and immediately recycles its receive descriptor. A successful
transmit retains its packet until one completion or cancellation. A rejected
submission leaves ownership with the caller. On detach, stop new submissions,
quiesce DMA, drain completions and wake waiters before recycling storage.
Discard stale notifications using the generation and transaction ID.

Use monotonic deadlines for ARP retries and blocked operations. Register a
waiter and recheck readiness before sleeping with all shared locks released.
Limit frames per scheduled pass so the console and timers remain responsive.
Map malformed requests to `Q9_ERR_PARAM`, an unavailable interface to
`Q9_ERR_NOTRDY` and exhausted allocation budgets to `Q9_ERR_MEMFUL`.
Keep timeout and would-block distinct in the endpoint result. Confirm their
native error mappings before freezing the ABI.

### Acceptance tests

- Start with a deterministic frame fixture and fake clock. Exercise duplicate
  paths, final close during a wait, failed retain, malformed input, ARP expiry,
  pool exhaustion and late completions after detach. All buffers must return
  to the initial free count.
- Run ARM64 QEMU virt with a virtio-net device. Audit the existing
  [dwio transport](../../driver/remote/dwio/README.md) for reusable MMIO
  discovery and queue code. Keep console framing in dwio. Test the two
  devices together and boot with the network device absent.
- Check the three interface queries against the configured `enet0`. Use an
  isolated peer to verify ARP and ICMP echo, then receive UDP from beam with
  count 3. Its loop emits four 1,000-byte datagrams numbered 0 through 3.
  Send a reply to a bound Q9 endpoint and check source address and payload.
- Repeat on a physical NIC after identifying its controller and verifying
  interrupt and DMA support. Reuse the same service and application binaries
  where the CPU ABI permits. Require a second architecture build before
  declaring the request layout portable.
- Follow with the existing tcpsend and tcprecv programs. Specify accept path
  allocation, stream EOF, partial writes and retransmission limits before
  enabling TCP. Verify a file transfer byte for byte.

### Decisions still open

Confirm the first physical NIC, the native timeout and permission mappings,
and the per-profile memory limits. Before enabling privileged operations,
specify who may configure interfaces, bind low ports or create raw endpoints.
Keep the first interface queries read-only.

## OS-9 reference

OS-9 documentation describes SOCKMAN, protocol handlers, and IFMAN as separate Internet components; it describes NFM and PKMAN as separate file managers. Microware's DAVID overview describes SPF as managing packet-based streaming networks and using protocol modules for protocols such as X.25 and UDP/IP. Q9 uses those distinctions to reason about interfaces, without requiring a one-for-one port.

- [OS-9/68K Internet overview](https://oldcomputers.dyndns.org/public/pub/manuals/os9/allen_bradley/17716411.pdf#page=22)
- [Microware OS-9 FAQ: SPF and DAVID](https://microware.com/index.php/support?faqid=3&view=faq)

### Installing the socket base from RAM

On a Zero card with the USB update loader, `/dd/MODULES/wifipi`, a working
station profile and the existing network base, boot the serial image built
with `Q9_RAM_SOCKETS=1` and `Q9_NETCHECK_SERIAL=1`. Run `socksetup` as
the system user. It checks the loaded module sequence against the SD
base, accepting the exact six-module PKMAN insertion on legacy cards.
It installs netip, sockman and sock under MODULES and ifconfig, netstat,
tcpecho, ping, netcheck and wget under CMDS before replacing q9boot. Each changed file is
staged, read back, renamed and checked again. Changed primaries get an
.old backup. A repeat with identical files leaves the backups alone.
Publication is per file. A power failure can leave a mix of editions.
If setup reports a failure, check .new and .old files before rebooting.
The loader, local Wi-Fi profile, firmware and startup are untouched.

### Optional SSH prototype

The ARM32 target uses a separate user command, SOCKMAN and a PKMAN
pseudo-terminal. The remote shell runs with **system privileges**.
Only start this on a trusted development network. Run `q9ssh` locally
for one connection. The command exits after the session. Rerun it
for another shell or one upload, or run `q9ssh daemon &` for up to two
simultaneous sessions on TCP port 2222. The server verifies the username `q9` and
the authorized public keys. User keys may be Ed25519 or ECDSA P-256; RSA is not built.
There is no password login, forwarding or general file browsing. The existing lab q9term protocol remains unencrypted.

Autostart is opt-in. On a provisioned development system, use
`q9ssh enable` to append `q9ssh daemon &` to the CR-terminated
`/dd/startup` procedure. Use `q9ssh disable` to remove that line.
Both operations take effect next boot, verify the staged file and rotate
the previous procedure to `/dd/startup.old`. Disabling autostart leaves
current sessions running. The supervisor replaces workers after disconnect
and reads authorization for each accepted connection. Sessions share the
system, so serialize updates and finish all writes before running `reboot`.

The following files are provisioned separately and must stay outside
build artifacts, version control and ordinary distribution sync.

| Location | Contents |
| --- | --- |
| /dd/ETC/sshhost.der | Pi private ECDSA P-256 host key in DER with named curve. Older cards keep it in /dd/SYS, which is read when this file is missing |
| /dd/SYS/sshkeys | Authorized client keys, one `ssh-ed25519` or `ecdsa-sha2-nistp256` line each, as in OpenSSH authorized_keys |
| /dd/SYS/sshuser.bin | Older single decoded public-key blob, used only when sshkeys is absent |
| ~/.ssh/q9-zero | Mac private client key, mode 0600 |
| ~/.ssh/q9-zero.known_hosts | Pinned host public key under alias q9-zero |

FAT provides no key isolation. Local programs and anyone holding the
card can read the host key and replace the authorization file. Protect
the card, and replace both identities after any suspected exposure.
`sshkeys` takes the text of OpenSSH `.pub` files. Blank lines and lines
starting with `#` are skipped. Lines with options such as `from=`, other key
types or damaged base64 reject the whole file, so a typing error never drops
a key silently; the server then reports `/dd/SYS/sshkeys rejected`.
Remove sshkeys and sshuser.bin to disable new sessions. End an active session
separately. The keys and the Wi-Fi profile serve different purposes.

The Mac can discover an idle SSH daemon on a selected LAN interface.
Use the interface that reaches the Zero. For example, with the interface
name in `NIC`, run these commands from Q9-OS.

```sh
python3 tools/image/q9ssh.py --discover "$NIC" --check
python3 tools/image/q9ssh.py --discover "$NIC"
```

The helper sends a 24-byte limited broadcast to UDP 2222. A waiting
daemon worker echoes a fresh 16-byte nonce with the reply marker. It
returns no hostname, keys or device identifier. Any host on that subnet
can learn that a Q9 SSH daemon is waiting. One-shot sessions do not
participate. Discovery reserves one UDP socket while a worker waits.
The reply supplies an address only. OpenSSH must verify the existing
host key before a shell, upload or reboot. Multiple responding addresses
in a discovery round cause an error. Use the manual prompt on networks
with client isolation, blocked broadcasts or multiple Q9 daemons.
Discovery runs afresh on each invocation and does not store addresses.

The local helper runs the installed OpenSSH clients. Enter the Zero's
address at its hidden prompt. Use `exit` to finish a shell. For example,
from Q9-OS with the daemon running, use the following commands.

```sh
python3 tools/image/q9ssh.py
python3 tools/image/q9ssh.py --send kernel/ports/arm32/build/resident/netip.mod --reboot
```

The Mac helper uses one outstanding 16 KiB SFTP request and lets TCP
control the transfer rate. When upgrading a Zero using the older radio
driver, update both `wifipi` and `netip` and reboot before testing sustained
uploads. For --send the receiver compares each complete file before publishing.
Repeating an identical upload checks the file without replacing the backup.

Repeat `--send` to install multiple files sequentially. Each successful
installation stands even if a later upload fails. A failed upload stops
the batch and skips the requested reboot. The helper sends `reboot`
once through a fresh authenticated shell. Reconnect to confirm the new
boot. The request itself cannot prove that the system restarted.

To test optional startup on disposable QEMU media, set `Q9_TEST_SSH_DIR`
to the absolute build directory containing q9ssh.mod, rng.mod and bcmrng.mod
before running `kernel/ports/arm32/test_wifi_sd.py`. No identity is required.

For general file copies, use an explicit remote filename and an existing
parent directory. For example, from the Mac run

```sh
python3 tools/image/q9ssh.py --discover "$NIC" --put demo /dd/scripts/demo
python3 tools/image/q9ssh.py --discover "$NIC" --get /dd/scripts/demo demo.copy
```

The helper runs modern OpenSSH scp over the wolfSSH connection. Q9
implements the SFTP v3 requests for one regular file per connection.
Use lowercase directory prefixes `/dd/scripts/`, `/dd/games/`,
`/dd/files/` or `/dd/cmds/`. The service does not create directories.
Paths are under 128 bytes. Each component can contain up to 63 ASCII
letters, digits, underscores, hyphens or dots, with no leading or trailing
dot. Remote globbing, recursive copies, legacy scp -O and metadata
preservation are unsupported. Copies preserve bytes, including CR endings.

Use a new destination on either end. The Mac publishes downloads by hard
linking a completed private file in the destination filesystem. The Zero
streams data to a temporary file in the target directory and renames it
on successful close after checking the size. A broken session discards
the partial file. Power loss may leave a reserved `q9scp0.tmp` or
`q9scp1.tmp` for local cleanup after stopping the service. Regular data
uses 32-bit file offsets. A new command goes directly under `/dd/cmds/`
and must be a single valid program module of at most 1 MiB whose embedded
name matches the destination. Installer targets remain reserved.
The file namespace excludes SYS, MODULES and the boot directory root.
These safeguards prevent accidental copies. The authenticated shell
still has administrative access.

For verified updates, `--send` uses a bare destination name. The receiver maps names to
fixed paths in `manager/network/paramblock/net_install.h`, validates the
module sequence, type, embedded names and checksums, and compares the
staged and published bytes against the authenticated upload. The receiver
allows initial creation of the validated `sntp` command on older cards.
All other targets must already exist and pass validation. A bootfile must match
the installed module layout exactly. The transfer limit is 1 MiB.
A changed resident service or bootfile needs a reboot to take effect.
The update channel authenticates the admin. It does not establish
independent publisher signatures or protect against an authorized
administrator installing an older version.

#### Remote commands and incremental deployment

Use the same pinned identity and discovery interface as the shell. Put
`--exec` last. The SSH exec request carries one Q9 program name and a
parameter string. These commands run on the Zero and return the program's
low eight exit-status bits to the local caller.

```sh
python3 tools/image/q9ssh.py --discover "$NIC" --exec mdir
python3 tools/image/q9ssh.py --discover "$NIC" --exec mfree
python3 tools/image/q9ssh.py --discover "$NIC" --exec netstat -r -n
```

The service uses the same PKMAN terminal and Q9 fork/load path as the
interactive service. Output and diagnostics share a stream. Use an
interactive shell for input, shell built-ins, redirection and pipelines.
The exec request allows up to 511 printable ASCII bytes and rejects
shell operators. Access is still system-level. Keep secrets out of
command arguments.

Use `--sync LOCAL REMOTE` for each selected file. The preview reads only
the remote inventory. An ordinary destination needs an existing parent
and the same filename rules as `--put`. A bare installer name uses
the same validation and recovery path as `--send`.

On ARM64 SD boots, `netip` is currently embedded in `/dd/q9boot`. A validated
`/dd/MODULES/netip` file can be staged, but the loader reuses the already
resident module of the same name and type. The file alone does not activate a
new version in this profile; update `/dd/q9boot` to activate it. A disk-only
network-module profile would need to omit the resident network modules and
load their `/dd/MODULES` copies during startup.

```sh
python3 tools/image/q9ssh.py --discover "$NIC" --dry-run --sync demo /dd/scripts/demo
python3 tools/image/q9ssh.py --discover "$NIC" --sync demo /dd/scripts/demo
python3 tools/image/q9ssh.py --discover "$NIC" --sync build/netip.mod netip --reboot
```

To build and deploy selected Zero components together, set `Q9_TOOLS_ROOT`
to the absolute Q9-Tools source directory. SSH builds require the local
wolfSSH and wolfSSL paths below. Select `wget` only with `Q9_TLS_ROOTS`
and `Q9_WOLFSSL` configured. The temporary build excludes the bootfile.

```sh
python3 tools/image/ddsync.py zero --discover "$NIC" --dry-run ping netip wifipi
python3 tools/image/ddsync.py zero --discover "$NIC" --reboot ping netip wifipi
```

The reserved SSH exec operation `q9sum` returns the disk SHA-256 or 64
dashes for a missing file. The final flag is `-` for data or an unloaded
module, `L` for a matching linked module, `S` for a different resident
image and `B` for a bootfile. The service releases only its own inspection
link. Unloaded commands load from disk on the next invocation. No running
process is replaced. With sync, `--reboot` requests one restart for a
changed bootfile or resident module, or a previously staged module.
After reconnecting, the helper authenticates and checks the results again.
An unchanged bootfile cannot establish which bootfile started the system.
Use a standalone `--reboot` if a prior bootfile update still needs activation.

For ordinary sync writes the SFTP path contains the old and desired hashes
after a reserved `/sync/` prefix. The worker checks the staged contents
and rechecks the current destination before renaming. The old file is
temporarily held as `q9scp0.bak` or `q9scp1.bak` in the same directory.
After an interrupted rename inspect that file for recovery before cleanup.
Successful ordinary sync removes the temporary backup. Serialize writers.
A batch stops at the first failure and keeps completed updates. Only
inventory queries retry automatically after an SSH disconnect.

For a private test build, point Q9_WOLFSSL and Q9_WOLFSSH at separate
clean upstream checkouts of wolfSSL v5.9.4-stable and wolfSSH
v1.6.0-stable. The build checks commit IDs and fetches nothing.
Use the same Q9_TOOLS_ROOT as for the base build.

```sh
Q9_ARM32_OUT=build/ssh sh kernel/ports/arm32/build.sh ssh
python3 kernel/ports/arm32/build_ssh.py --out /tmp/q9-ssh-test \
    --wolfssl "$Q9_WOLFSSL" --wolfssh "$Q9_WOLFSSH" --tools "$Q9_TOOLS_ROOT" --test
```

The first command builds three files. Place bcmrng and rng in MODULES
and q9ssh in CMDS, stripping .mod. The second command runs a host-only
loopback test with disposable keys. A full serial build with Q9_RAM_SSH=1
embeds wifipi, netip and q9ssh for a single RAM trial. It still needs the two RNG
files and identity files on the card. The normal image excludes SSH.
Review the upstream GPL/commercial terms before distributing linked
binaries. No upstream source or private key is vendored here.

### Wired discovery

The optional ARM64 genet module exposes a GENET v5 revision and PHY
probe. Its test exercises the MDIO timeout, missing PHY and latched
link status. The PC startup inventory reports the bus-zero Ethernet
class, vendor/device ID, BAR0 and command bits without enabling DMA.
These discovery paths still require physical verification and packet
drivers before either machine can obtain a lease using this stack.

## Pi 400 Wi-Fi RAM trial

The Pi 400 SD1 driver controls the radio through GPIO34–39 and the firmware
GPIO expander. EMMC2 stays available for the SD card. The pre-boot CIS can
report the same product code as the Zero. ChipCommon 0x15294345 selects
the BCM43456 profile. The shared Broadcom driver uses the first R4 register
and wrapper descriptors, halts the core, checks the 800 KiB TCM layout,
verifies the image and board settings by readback, and sets the reset vector.
After the SDPCM mailbox handshake it queries the version, loads CLM data
and runs a passive scan. The diagnostic displays only a count of access points.

Build the Pi 400 SD-based RAM trial with `Q9A_WIFI_PROBE=1` and the resident
`update` command. After the normal USB RAM boot, run
`python3 tools/image/update_tool.py wifi-trial DIRECTORY` on the Mac and
`wifiprobe` at the Pi prompt. Use a directory containing these files from
[RPi-Distro firmware-nonfree revision 323b1ec](https://github.com/RPi-Distro/firmware-nonfree/tree/323b1ec66b69c7b8f0f5cfa47e282d085b2e129e/debian/added-firmware/brcm).

- `brcmfmac43456-sdio.bin`
- `brcmfmac43456-sdio.txt` (Pi 400 board settings)
- `brcmfmac43456-sdio.clm_blob`

The host verifies SHA-256 before sending. The trial borrows the existing
update staging area and block transfer protocol. Each file is length-limited
and checked against its size and CRC on the Pi. No boot handoff or SD write
occurs during the radio test. Rebooting discards the trial. The passive
command requests no credentials.

For WPA2 Personal, also set `Q9_WOLFSSL` to a clean local checkout of the
revision pinned in `tools/q9build/wolf.py` when building. The pinned BCM43456
firmware reports unsupported (-23) on `sup_wpa`. The shared host supplicant
handles the initial WPA2-PSK/CCMP exchange with wolfCrypt. Without wolfSSL
this radio can scan but cannot join. The Pi Zero retains its firmware path.

Run the same host command and start `wifijoin` on the Pi. The host confirms
the scan only. Enter the SSID and passphrase on the Pi keyboard at the
hidden prompts. Escape cancels. The SSID must appear in the scan. The
driver clears the input and handshake buffers. The connection stays up
when the command exits. Rebooting loses the RAM image and the connection.
The trial has no background reassociation or group rekey support. It is
intended for short development sessions.

### Optional Pi 400 enrollment

With a writable SD installation, use `wifijoin save` once in place of
`wifijoin`. Use the same firmware sender and enter both fields on the Pi
keyboard. After successful host WPA2 authentication, the command creates
`/dd/ETC/wifi.pmk` exclusively, closes it and compares a fresh read with
the original record. Existing files are never replaced. A failed write
can leave an incomplete record. Remove it before retrying.

This uses the [77-byte PMK format](bench-profile.md) shared with the Zero.
The file contains the SSID and a derived WPA2 key, with no passphrase.
**Anyone who can read this FAT file can use the network.** The CRC detects
corruption only. Exclude the file from shared images, backups and exports.
Older cards keep the record in `/dd/SYS/PI400.PMK`, which is read when
`/dd/ETC/wifi.pmk` is missing. Delete both to prevent reuse on future joins. Deletion does
not revoke copies or end an active connection.

Later `wifijoin` calls use the file automatically. A missing file selects
hidden manual entry. Invalid profiles fail without prompting. Only the
profile persists. The RAM trial still needs the Mac firmware sender and
does not change the SD bootfile or startup script.

### Native resident service

The `/net` descriptor binds the `netip` file manager to `wifipi`. The generic
native local manager attachment (kind 0x8001) supplies a driver instance,
owned path requests and a poll callback. IOMAN contains no protocol or
board logic. The ARM64 manager uses the same module entry, DHCP, ARP,
IPv4, ICMP, UDP, DNS and TCP engine as the parameter-block port. The
current native path exposes one outstanding query per interface.
The manager continues polling between commands and across path closes.
It obtains a lease on the first request after association.

- `ping` sends four echo requests, one per second, and reports each reply
  with its hop limit and time, then the loss and the round-trip times.
  Without a host it asks the gateway. `ping hostname` resolves a name, while
  `ping 192.0.2.1` accepts a dotted IPv4 literal. `-c count` changes the
  number. A lost request is reported, not repeated.
- `wifiscan` (Pi 400) lists the access points in range with signal, channel,
  hardware address, protection and name, strongest first. It works beside a
  running association and marks the current access point. If the radio is
  off, the superuser starts it from the firmware files in `/dd/SYS/WIFI`.
  Programs use `Q9_SS_WIFI_SCAN` from `q9wifi_scan.h` on a `/net` path.
- `dnslookup hostname` checks name resolution without printing the address.
- `netstat` and `netstat -s` show receive, transmit, drop and retransmission counters.
- `tcpcheck example.com` resolves a host, connects to port 80, sends an HTTP
  HEAD request and checks the response status line prefix. A reply confirms
  bidirectional TCP even if the server refuses the request. This check uses
  cleartext HTTP and sends no credentials.

The `/sock` descriptor shares the resident `netip` instance with `/net`.
After `wifijoin`, programs can use `q9socket.h` for independent nonblocking
streams and datagrams. The first socket SetStat selects the path type. Both
calling conventions use `manager/network/common/socket_path.h` for socket
state, status operations, stream I/O and last-close release. Native local
manager ABI 2 supplies a synchronous lookup of a caller's same-device path
for accept. Rebuild IOMAN and netip together. The native adapter rejects
serial pairing flags. No listener starts automatically.

For host tests, set `Q9_TEST_BRCM43456_DIR` to the absolute firmware
directory and `Q9_WOLFSSL` to the local checkout before running
`sh manager/tests/run_shared_io_tests.sh`.

### Pi 400 SD networking and SSH

An opted-in SD installation can boot without the USB sender. Build the SD
image with `Q9A_WIFI_PROBE=1`. The default SD core profile places the
six network programs in `/dd/CMDS`. Set `Q9A_NETWORK_DISK=1` explicitly
when combining this with a resident recovery command. The kernel, managers, descriptors and
drivers stay in `/dd/q9boot`. Build the optional SSH program separately
after the SD build. With LLVM on PATH and existing pinned source checkouts,
run from Q9-OS

```sh
python3 kernel/ports/arm64/build_ssh.py \
  --out "$BUILD" --tools "$Q9_TOOLS_ROOT" \
  --wolfssl "$Q9_WOLFSSL" --wolfssh "$Q9_WOLFSSH"
```

Install `$BUILD/modules/q9ssh.mod` as `/dd/CMDS/q9ssh`. The optional local
build does not fetch dependencies or put SSH keys in a distribution.
A normal distribution sync can replace startup. Preserve the local startup
entries when updating the rest of the system.

Place the verified 43456 SDIO binary, board settings and CLM files under
`/dd/SYS/WIFI` using the three names defined in `include/q9wifi_files.h`.
Keep `/dd/ETC/wifi.pmk` on the individual card. The optional
`Q9_ENROLL_PI400` build of the removable ddsync receiver accepts just those
three additional firmware paths and the two SSH identity files. Use that
receiver only in a trusted RAM session for initial provisioning. The normal
receiver cannot install the keys. No receiver accepts a PMK upload.

For a Pi 400 with a saved profile and no later startup commands that need
the network, end the root `/dd/startup` script with `wifijoin auto &`
and a carriage return. SysGo can then start the interactive shell while
the radio joins. Wait for a successful `ping` before using the network.
Keep the join in the foreground when a subsequent command needs the link.

With a unique ECDSA P-256 host key in `/dd/ETC/sshhost.der`, the authorized
client keys in `/dd/SYS/sshkeys` (or one blob in `/dd/SYS/sshuser.bin`), and the corresponding host
public key pinned on the Mac, append these two CR-terminated lines to the
root `/dd/startup` file

```sh
wifijoin auto
q9ssh daemon &
```

Automatic mode reads all three firmware files from FATFM, sends ordered
chunks to the device and uses the same probe, CRC checks, WPA2 handshake
and DHCP service as the USB-assisted trial. A missing profile or file
fails without prompting. A radio that does not start is tried three times.

After the join the network service keeps the link. Several access points may
share the network name: the driver scans, joins the strongest one by its
BSSID and tells the firmware not to roam, because the WPA2 keys belong to one
access point. The driver answers group key renewals and a repeated third
handshake message for as long as it is associated. When the link is lost,
when no DHCP lease arrives, or when a gateway that has answered before stays
silent for three checks (one every 20 seconds), it scans and joins again.
Failed attempts are repeated after 2 seconds, then at growing intervals of up
to 30 seconds. The first join gets the same treatment. The derived key stays
in driver memory until the radio is switched off. TCP connections do not
survive a new join. The SSH daemon reopens its listener.

SSH uses TCP 2222 and UDP 2222 for discovery. The daemon shares the Zero's
wolfSSH service, shell bridge, SFTP transfer code and verified installer.
The native PTY master paths are `/pty/0` and `/pty/1`. Their SCF endpoints
are `/tty0` and `/tty1`. The native `/rng` path reads BCM2711 RNG200 bytes.
Access grants a system shell. Local programs and card holders can read or
replace files on FAT. Remove the daemon line to disable autostart, and
remove the authorized blob to block new logins. Reboot to end live sessions.

### Outbound SSH and file transfers

The optional ARM32 and ARM64 SSH builds produce three modules. Install
`ssh`, `scp` and `q9ssh` in `/dd/CMDS`, removing the `.mod` suffix.
The small front ends run the shared `q9ssh` engine. Reboot after replacing
that engine if the SSH daemon is running.

For short commands, create `/dd/SYS/sshconfig` with one space-separated
record per host. Replace the example values with the server's IPv4 address,
port, username and independently verified ECDSA fingerprint.

```text
mac 192.168.1.10 22 username SHA256:HOST_FINGERPRINT
```

Keep aliases unique. Use ASCII lines without tabs, at most 160 characters
each and 16 KiB total. Protect this file from modification because it
determines which server receives your password. Never put passwords in it.

For public-key authentication, run `q9ssh keygen` once as the system
user. This uses `/rng` to create a dedicated P-256 client identity in
`/dd/SYS/sshclient.der` and refuses to replace an existing file.
`q9ssh pubkey` prints the public key again. Install only that public line
in the remote account's `~/.ssh/authorized_keys`. On OpenSSH, prefix
the line with `restrict,pty ` to allow terminal sessions while disabling
forwarding and user SSH startup scripts. Append a space and `key` to the
chosen alias in `sshconfig`. For example,

```text
mac 192.168.1.10 22 username SHA256:HOST_FINGERPRINT key
```

Both commands check the server fingerprint. A keyed entry fails if the
key is missing or rejected. Remove the `key` suffix to use passwords again.
The unencrypted private key on FAT is readable by local programs and
anyone holding the card. Revoke access by removing the matching public
key on the server. The inbound service's host and user keys are separate.

```sh
ssh mac
scp mac:hello.txt /dd/hello.txt
scp /dd/hello.txt mac:Documents/
```

The shell front end selects window translation when the console reports
a screen size. Use `ssh -w mac` to request it explicitly.
Each copy uses one SFTP v3 session over SSH. A relative remote path starts
in the server's initial directory. A trailing slash on the destination
appends the source filename. Supply one regular file, with no spaces in
either path. The destination must be new. There is no glob expansion,
recursive copy, permission preservation or resume. An interrupted upload
can leave a partial remote file. Check it before retrying.

The shared `q9ssh` program also has an outbound client on the ARM32 and ARM64
socket-enabled builds. Connect to an IPv4 host that allows SSH password
authentication with:

```sh
q9ssh connect [-w] 192.168.1.10 22 username SHA256:HOST_FINGERPRINT
```

Use `connect -w` in a WinMan window. Update WinMan and the SSH command
together. The shared terminal in `lib/terminal` keeps two text screens,
tracks cursor and scrolling margins, and maps ANSI colors to the nearest
default WinMan palette entry. The client reports the current text grid and
subsequent size changes to the SSH server. Omit `-w` for an ANSI-capable
serial terminal. The emulator targets text applications. It approximates
line drawing with ASCII, replaces other non-ASCII glyphs with question
marks, and ignores unsupported controls including mouse and clipboard
requests.

During a session, Ctrl+C goes to the remote program. Press Ctrl+] to
disconnect locally. For a shortcut, put the command in a procedure file
under `/dd/SCRIPTS` and append `</term` for the console or `</t0` for
serial input. Otherwise the procedure file supplies standard input.
Keep the password out of the file.

The client asks for the password without echoing it and checks the host key
against the supplied OpenSSH SHA-256 fingerprint before authentication. On a
Mac, obtain the ECDSA host fingerprint with
`ssh-keygen -lf /etc/ssh/ssh_host_ecdsa_key.pub -E sha256`. Direct IPv4
connections use password authentication. Its protocol and terminal
code live in `manager/network/ssh` and are shared across ports. Other ports
can build the same client when they provide the Q9 socket and console APIs;
they do not currently include those network services.

For the enrolled Mac identity, the private key, public key and pin file
are `~/.ssh/q9-pi400`, `~/.ssh/q9-pi400.pub` and
`~/.ssh/q9-pi400.known_hosts`. Use `q9-pi400` as the host alias. Run

```sh
python3 tools/image/q9ssh.py --identity ~/.ssh/q9-pi400 --discover en0
```

Select the Mac interface on the same LAN. The Pi 400 client appends a
16-byte SHA-256 tag over the fresh nonce and authorized public blob to
its discovery request. The server echoes matching requests. The tag
selects a responder and provides no authentication. OpenSSH still requires
a pinned host key and a client signature. If broadcast delivery fails,
use `netstat -i` on the Pi and omit `--discover en0` in a local terminal
to enter the address at a hidden prompt.

Add `--exec ping` to run one command. Add
`--sync "$BUILD/modules/ping.mod" ping` to compare and update a command.
A normal disk command takes effect on its next load after old references
are released. A resident change needs a matching bootfile and reboot.
