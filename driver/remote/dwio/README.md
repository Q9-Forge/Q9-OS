# dwio: DriveWire byte driver

`dwio` is a lowercase Drvr module, separate from the `rfm` FMan module.
It owns virtio-MMIO discovery, split receive/transmit queues, stream failure
state and transaction deadlines. RFM sees only begin/read/write/abort callbacks;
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
virtio-console is negotiated. I/O polls with IRQs masked, so other processes
pause during a transaction. Failed or malformed streams retire until reboot;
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
