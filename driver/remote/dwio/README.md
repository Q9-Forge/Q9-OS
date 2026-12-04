# dwio: DriveWire byte driver

`dwio` is a lowercase Drvr module, separate from the `rfm` FMan module.
It owns virtio-MMIO discovery, split receive/transmit queues, stream failure
state and transaction deadlines. RFM sees only begin/read/write/writev/abort callbacks;
it has no MMIO accesses or architecture assembly. All mutable driver state is
caller-supplied and the module image is immutable/reentrant.

The [dd descriptor](desc/dd.json) selects the manager/driver, host root,
MMIO window, slot count/stride and timeout. IOMan resolves these module
references on first I$Open, initializes dwio and rfm, validates their callbacks,
and registers the device route. It does not hardcode `/dd`, `rfm` or `dwio`.
The current table supports one SCF device and one RFM device.

Default configuration: `/dd` maps to host `/DD`, read-only, 500 ms per
transaction; virtio base 0x0a000000, 32 slots spaced 0x200. The driver validates
that QEMU machine profile before MMIO. Only modern VERSION_1, single-port
virtio-console is negotiated. Queue completion interrupts wake the requesting
process; other ready processes continue running while the host responds. Failed or malformed streams retire until reboot;
there is no ambiguous replay. Descriptor attachment is retained until reboot.
The driver connects lazily on the first transaction; a normal console boot
needs no DriveWire device or server.

The `dd` Desc module uses Q9's LP64 descriptor organization with version-2
native extension: host-root string offset, timeout, slot count and stride.
The remote device type 0x8000 is Q9-specific, not a Microware type assignment.
All name/root offsets and settings are validated; failed attachment unlinks
acquired references. `Q9A_DD_CONFIG` selects another JSON configuration.
The host root is a single absolute device directory name; aliases preserve
file name case when translating the guest prefix to that host prefix.

From Q9-OS:

```sh
sh kernel/kernel_arm64/run_rfm.sh
python3 kernel/kernel_arm64/tests/rfm_test.py
python3 kernel/kernel_arm64/tests/remote_attachment_test.py
```

Use `mdir -e`, `ident -m dd` and `dump -m dd` to inspect the components.
`dd`, `rfm` and `dwio` have zero links before the first remote open and one
attachment reference afterward. Dynamic detach/reattach is future work.

The internal transport ABI is version 4. RFM WRITE/WRITLN submits its header and
payload together with `writev`, using one two-descriptor chain and one TX
notification/completion per request. The source is copied into driver-owned
buffers before submission; delayed completions after a timeout cannot access a
returned caller buffer. Single writes support 4096 bytes; paired writes support
a header up to 512 bytes plus a 4096-byte payload. RX processing copies contiguous
spans instead of checking packet boundaries for each byte.

The DriveWire byte stream, opcodes and single completion status byte are unchanged.
This follows the [Virtio descriptor-chain rules](https://docs.oasis-open.org/virtio/virtio/v1.3/virtio-v1.3.html).
The transport supplies completion-interrupt and wait callbacks. RFM suspends its
private worker while waiting, and the kernel enforces transaction deadlines from
timer interrupts. Rebuild dwio, RFM and IOMan together when updating this internal ABI.

`tests/async_io_test.py` delays real server replies to verify CPU and console
progress, FIFO ordering, cancellation and timeout behavior without request replay.

`tests/dwio_test.py` measures two TX notifications/completions for separate
header/payload writes and one for the combined request. It covers 70000 queue
submissions, 16-bit ring wraparound, maximum-size writes and failure cases with
ASan/UBSan. `tests/rfm_wire_test.py` checks WRITE and WRITLN's unchanged framing
and status errors; `tests/rfm_test.py` verifies binary writes/readback through
QEMU and the real DriveWire server, including payloads beyond 512 bytes.
