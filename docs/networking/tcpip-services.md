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
The diagnostic supports neither arbitrary targets nor general sockets.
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
* `q9_dns_start` and `q9_dns_finish` use the first DHCP resolver for a
  single A question. The caller supplies the request ID. The parser
  validates the question and owner, including compressed names. No
  search list, CNAME chasing, cache or TCP fallback is provided.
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
short-frame limit. Gaps require retransmission. The receiver
trims duplicate prefixes and delivers contiguous bytes only.

The retransmission timer uses smoothed round-trip time and variation,
with a one-second floor, exponential backoff and a 60-second ceiling.
Retransmitted data produces no timing sample. A normal flight gets two
retries. Persist probes can continue while the peer has no receive room.
Applications should impose their own deadline. A released connection
in TIME_WAIT retains a compact record for 120 seconds to handle a repeated
FIN. There are 32 such records. If full, a stream slot retains its own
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
one outstanding segment per stream, predictable initial sequence numbers,
no out-of-order queue and no congestion window growth.

**Test coverage**

* `sh manager/tests/run_shared_io_tests.sh` exercises small peer windows,
  delayed and partial ACKs, persist probes, sequence rollover, stale
  handles, resets, retransmission and simultaneous connections. With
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
   `netcheck HOST` using a numeric IPv4 address or a name with a direct
   DNS A record. The argument is visible on the console. Do not include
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
It installs netip, sockman and sock under MODULES and ifconfig, netstat
and tcpecho under CMDS before replacing q9boot. Each changed file is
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
simultaneous sessions on TCP port 2222. The shell accepts no remote exec
requests. The server verifies the username `q9` and one public key.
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
| /dd/SYS/sshhost.der | Pi private ECDSA P-256 host key in DER with named curve |
| /dd/SYS/sshuser.bin | Authorized client's decoded SSH public-key blob |
| ~/.ssh/q9-zero | Mac private client key, mode 0600 |
| ~/.ssh/q9-zero.known_hosts | Pinned host public key under alias q9-zero |

FAT provides no key isolation. Local programs and anyone holding the
card can read the host key and replace the authorization file. Protect
the card, and replace both identities after any suspected exposure.
Remove sshuser.bin to disable new sessions. End an active session
separately. The keys and the Wi-Fi profile serve different purposes.

The local helper runs the installed OpenSSH clients. Enter the Zero's
address at its hidden prompt. Use `exit` to finish a shell. For example,
from Q9-OS with the daemon running, use the following commands.

```sh
python3 tools/image/q9ssh.py
python3 tools/image/q9ssh.py --send kernel/ports/arm32/build/resident/netip.mod --reboot
```

Repeat `--send` to install multiple files sequentially. Each successful
installation stands even if a later upload fails. A failed upload stops
the batch and skips the requested reboot. The helper sends `reboot`
once through a fresh authenticated shell. Reconnect to confirm the new
boot. The request itself cannot prove that the system restarted.

To test optional startup on disposable QEMU media, set `Q9_TEST_SSH_DIR`
to the absolute build directory containing q9ssh.mod, rng.mod and bcmrng.mod
before running `kernel/ports/arm32/test_wifi_sd.py`. No identity is required.

The upload protocol implements only the sequential SFTP v3 writes used
by modern scp. Use a bare destination name. The receiver maps names to
fixed paths in `manager/network/paramblock/net_install.h`, validates the
module sequence, type, embedded names and checksums, and compares the
staged and published bytes against the authenticated upload. Network
updates can only replace existing valid files. A bootfile must match
the installed module layout exactly. The transfer limit is 1 MiB.
A changed resident service or bootfile needs a reboot to take effect.
The update channel authenticates the admin. It does not establish
independent publisher signatures or protect against an authorized
administrator installing an older version.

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
