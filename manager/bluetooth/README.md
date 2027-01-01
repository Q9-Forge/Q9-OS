# Bluetooth I/O design

Applications use IOMan as they do for the other Q9 devices. A Bluetooth
adapter descriptor such as `/bt0` will select a controller transport.
IOMan owns attachment, detachment, and path lifetime. A privileged Bluetooth
host service owns discovery, connection, pairing policy, and bond storage.
A user command can ask that service to scan, pair, or connect using normal
path and status operations. Bluetooth peers do not need separate IOMan
descriptors to type or move the pointer.

The controller driver moves Bluetooth Host Controller Interface (HCI) packets.
Use a USB HCI adapter on the first supported platforms. A board-specific UART
transport can use the same host service later. Keep firmware loading and
controller setup in the transport. Use an established BLE host stack for
L2CAP, ATT/GATT, and the Security Manager Protocol. The stack owns keys and
access to its private bond store. Q9 policy deals only in resolved peer
identities, pairing decisions, and the link security reported by the stack.

## Pairing and reconnect

`service.c` owns the connection state machine shared by Q9 ports. An explicitly
requested pairing opens a connection, asks the host to secure it, and waits
for user confirmation of the host's pairing challenge. A keyboard may require
a displayed or entered passkey. Just Works requires explicit acceptance and
records that the peer was not authenticated with a passkey or number comparison.
An unsolicited link, a stale session callback, or a link with insufficient
security cannot send input to Q9.

Once the connection is encrypted and bonded, the service discovers the HID
characteristics through the backend and enables its boot reports. A new bond
is committed only after setup succeeds. The backend discards provisional bond
material when an uncommitted pairing is cancelled. Reconnect uses the stored
bond and its authentication policy and rejects a new pairing challenge.
The host service can restore saved HID peers at boot. An ordinary dropped
link releases input state immediately and reconnects with a bounded retry
delay. Forgetting a peer disconnects it and erases its saved bond.

A keyboard or mouse follows this path:

```text
controller transport → BLE host → HID over GATT boot reports
    → shared HID input → SCF / WinMan → existing console or focused window
```

`hog_input.c` implements the last report boundary for boot keyboards and mice.
The host must discover the input characteristics and confirm the bond and link
security. The profile selects Boot Protocol and enables notifications through
the host's GATT write callback before opening a peer. The host supplies a
distinct session identifier for each connection lifetime.
On disconnect or loss of encryption, close the peer before recycling its
state. This stops repeat and releases that mouse's held buttons without
releasing buttons on another mouse. The HID queue and keymap are shared with
USB input. Reports delivered in normal Report Protocol need the device's
Report Map and a separate decoder.

## Bond storage

`bonds.c` journals sealed snapshots in two files through `bond_files.c`.
Each update writes and verifies the inactive slot. On startup the journal
loads the highest valid generation. Forgetting a peer also removes the
previous snapshot. `bond_wolf.c` uses the existing wolfCrypt AES-GCM and
random generator APIs. It requires a protected machine key supplied
separately from FAT. Keep the store closed until that key is available.

`nimble_bonds.c` imports and exports established NimBLE security records.
Run it on the host worker and restore records into the volatile NimBLE store
before starting automatic reconnect. Commit a newly paired peer to the
sealed journal after Q9 successfully completes HID setup.

The shared USB HCI transport in `driver/bluetooth` selects the legacy
Bluetooth interface and handles class commands, interrupt events and bulk
ACL data. It implements the
[Bluetooth USB transport specification](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-62/out/en/host-controller-interface/usb-transport-layer.html).
The shared USB host adapter can configure these endpoints through xHCI.
Calls run on one worker, and the USB binding must quiesce transfers before
releasing transport buffers.

`usb_register.c` registers HCI as an optional USB bus client, including
rollback on configuration failure and release after the USB endpoints are
quiesced. `nimble_hci.c` forwards packets through the transport API in
[NimBLE 1.9.0](https://github.com/apache/mynewt-nimble/tree/da7e3256da3ba80b232df880f40d8359311cc62e).
The Pi Zero TinyUSB class binding in `driver/usb/bcm/bluetooth.c` uses the
same HCI transport with a USB Bluetooth adapter. It registers only after
the service supplies a receive sink. The built-in Pi Zero W UART radio
requires its own transport.

`npl/runtime.c` implements the shared NimBLE event queue, timers, mutexes and
semaphores against platform clock, task, critical-section and wait callbacks.
The host worker needs a separate I/O worker to service HCI replies.
`nimble_hid.c` discovers boot protocol and keyboard and mouse report
characteristics on bonded encrypted connections. It finds each notification
descriptor within its own characteristic range and reports the result to the
service worker.

The wolfCrypt vault accepts a protected key loader and clears the key
on failure and shutdown. Its runtime requires a platform keystore and an
initialized CSPRNG. FAT stores the authenticated ciphertext.

For Classic HID on a Mac Pro without a local keystore, the Studio broker
in `tools/image/studio_bt_unlock.py` can deliver the vault key after boot.
Compile `tools/image/macos/btkeychain.swift` to a persistent path, then pass
that executable to the broker as `--keychain-helper` along with the Q9
`--address` and pinned SSH `--identity`. Run once with `--enroll
--install-agent`. The LaunchAgent runs in the Studio user's login session
and needs access to that user's unlocked Keychain.

The broker verifies the Q9 SSH host identity before requesting the key
from Keychain. The authenticated SSH exec channel stages the key in RAM
for a single privileged `/bt0` worker. Q9 writes authenticated encrypted
bond records to the volume under `SYS`. Preserve the Studio Keychain
entry to retain access to those bonds.

Shared `sysgo` launches the optional installed `/dd/CMDS/btserve` module.
`nimble_worker.c` dispatches GAP events to the Q9 service, checks pairing
consent, and accepts input only after the HID subscription writes complete.
The worker loads the protected journal before scheduling reconnects.

`cmds/btserve` supervises the controller through a privileged IOMan path.
The local `btfm` manager in `ioman.c` gives one worker exclusive access,
forwards bounded poll requests, and releases the controller on ordinary
close or process exit. Acquisition requires the controller device to
initialize its protected bond provider. The IOMan protocol carries service
status and lifecycle requests.

`nimble_device.c` hands IOMan requests to the host worker and starts
NimBLE only after opening the authenticated journal through a protected
key session. The IOMan path polls published state without waiting inside
kernel I/O. Shutdown drains host callbacks before clearing the journal
and key session.

The Pi Zero TinyUSB path and Dell xHCI path expose a private HCI transport
binding for trusted platform drivers. `nimble_usb_worker.c` queues owned
NimBLE packets for that USB worker and rejects traffic to a replacement
controller until the host session restarts. The interface passes driver
pointers only between trusted modules.

`native_runtime.c` joins the shared device lifecycle, protected key
callbacks, the USB worker and the upstream NimBLE host. The host is started
only after the USB worker has a controller and the key provider has opened
the journal. The two scheduled entry points keep HCI traffic moving while
the host waits for replies. The host uses the adapter's public address and
stores temporary pairings in RAM. Shutdown waits for NimBLE, drops the USB
binding and clears the protected key session.

Each target still needs a native scheduler binding that runs both entry
points, the installed IOMan driver, and a hardware key provider. The ARM32
command and x86-64 command and manager can be built separately. Test
controllers and the synthetic QEMU key provider are excluded from the
production manifest.

The Classic runtime uses the same `/bt0` lifecycle and an independent sealed
bond journal. It binds the shared USB HCI transport, opens the protected key
session before starting the radio, and restores saved Classic link keys on the
host worker. `classic_hci.c` implements outbound legacy PIN pairing and the
Basic Mode HID Control and Interrupt channels for boot keyboards and mice. Its tests
run the HCI and HID packet sequence against a simulated controller. The native PC disk profile installs the Classic worker and its `/bt0`
descriptor when built with `Q9_X64_DISK=1 Q9_X64_SSH=1 Q9_X64_BT_CLASSIC=1`.
Use the native SSH build dependencies and the Studio key broker described
above. The simulated controller profiles are for emulator tests.

## Verification

From the Q9-OS root, the optional binaries can be built separately:

```sh
sh kernel/ports/arm32/build.sh bluetooth-worker
Q9_X64_BT_MODULES=1 sh kernel/ports/x86_64/build.sh build/ble-modules
```

Run the host and emulator regressions with:

```sh
python3 manager/bluetooth/tests/test_hog_input.py
python3 manager/bluetooth/tests/test_bond_disk.py <Pi Zero QEMU build directory>
python3 manager/bluetooth/tests/test_bond_crypto.py <NimBLE source> <wolfSSL source> <wolfSSL static build directory>
python3 manager/bluetooth/tests/test_nimble_native.py <NimBLE source>
python3 driver/usb/tests/usb_host_test.py
python3 driver/usb/tests/usb_xhci_test.py
Q9_X64_DISK=1 Q9_X64_TEST_BT=1 sh kernel/ports/x86_64/build.sh build/ble-ioman-test
python3 manager/bluetooth/tests/test_ioman_qemu.py build/ble-ioman-test
python3 driver/video/winman/tests/windows_test.py
```

The WinMan test sends simulated BLE notifications through the same input
queue as USB and checks console input and pointer movement. The standalone
tests cover pairing consent, failed bond commits, restore after service
restart, reconnect, downgrade rejection, forgetting, multiple input sources,
malformed notifications, key repeat, and disconnect cleanup.

The disk test pairs a simulated Classic keyboard and mouse, saves both bonds on a disposable Pi Zero QEMU image, and verifies concurrent reconnect on a fresh boot. It also checks durable bond removal. The
host crypto test links real wolfCrypt and exercises the NimBLE store API
against a simulated in-memory database. It checks wrong-key rejection,
recovery from an invalid slot, key restoration, and forgetting a bond.
The Pi Zero QEMU guest runs the shared USB HCI simulation for registration,
command and ACL traffic, failed attach cleanup, and reattach. With
`Q9_NIMBLE_ROOT` it also runs the scheduler and HID discovery against
simulated worker and GATT callbacks. Set `Q9_BT_BOOT_WORKER_TEST=1` with a
rebuilt kernel to exercise the shared startup hook using a fixture module. QEMU also exercises xHCI
bulk OUT, bulk IN and short completion with a read-only USB SCSI INQUIRY,
alongside the existing HID and hot-unplug cases.

The x86-64 disk test runs real shared IOMan and `btserve` against a fixture
device. It checks automatic startup and repeated release and reopen using the shared device lifecycle. The
host IOMan test also checks privilege and refusal when the device reports
that its protected key is unavailable.

Set `Q9_BT_UPSTREAM_TEST=1` with `Q9_NIMBLE_ROOT` for the Pi Zero QEMU run
to link and run upstream NimBLE in the guest. It checks protection-provider
refusal, HCI synchronization with a simulated controller, and worker
shutdown and restart. The test provider uses synthetic data.
