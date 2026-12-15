# Q9 TCP/IP services design

**Status:** Proposed architecture; no general TCP/IP stack is implemented yet.

## Purpose

Define how Q9 should provide TCP/IP across ports while keeping hardware code port-specific, protocol code shared, and application I/O consistent with Q9's module and path model.

OS-9's SPF, SOCKMAN, IFMAN, NFM, and PKMAN are useful precedents, not a required Q9 module list. Q9 should preserve separate interfaces where they provide distinct value, but must not create managers just to reproduce names or add wrappers around shared code.

## Current Q9 baseline

- IOMAN routes paths to the selected file manager and device driver. It should remain protocol-agnostic.
- There is no general TCP/IP stack or implementation of SPF, SOCKMAN, IFMAN, or NFM in Q9. `include/q9io_32.h` contains legacy device-type values for some of these names; those values are not implementations or a cross-port ABI.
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

### Application-facing managers

**SPF** is the path-oriented protocol-stack interface. A path selects or creates an endpoint and its protocol composition; ordinary path operations carry data, while file-manager-specific services configure protocol parameters. SPF is the natural place for explicitly stacked or streaming protocols. It is not itself the TCP/IP implementation.

**SOCKMAN** is appropriate when Q9 applications need socket semantics: local and peer addresses, bind, connect, listen, accept, datagram boundaries, shutdown, and socket options. These operations do not fit plain sequential read/write alone, so SOCKMAN should have a documented path and I/O-service ABI rather than hiding socket behavior in ad hoc calls.

SPF and SOCKMAN should share endpoint, transport, and packet state through the network service. Implement only the front end needed by the first Q9 applications; add the other when an actual application needs its distinct semantics. Do not make two managers merely to mirror OS-9.

**NFM** is deferred. If Q9 needs remote file access, define its remote filesystem protocol and security model separately, then have NFM consume the shared transport service. Do not bake remote files into TCP/IP or make local RBF/FAT managers network-aware.

**PKMAN** is deferred and independent. Add pseudo-terminal support if Q9 needs a remote interactive shell to appear as an SCF device. Keep terminal emulation out of the network protocol service.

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

## First implementation proposal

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
