# USB and Q9 I/O design

## Purpose

This document defines how USB host support should fit into Q9's I/O hierarchy and how USB code should be split between common protocol code and board-specific hardware code. It is a target design, not a claim that every layer is implemented today.

USB host devices can expose different functions. A keyboard is a character input device; a mass-storage device is a block device. Both functions must be able to use the same host controller and USB bus without making the filesystem manager or SCF know about USB.

## Q9 I/O paths

The host controller and bus are shared infrastructure. USB class drivers expose functions through the existing Q9 I/O contracts:

```text
IOMAN
├─ SCF manager → /term descriptor (scpicns)
│  └─ input binding → HID character driver ─┐
└─ filesystem manager → disk descriptor     ├→ USB host/bus service → xHCI → platform hardware
   └─ usbmsc block driver ──────────────────┘
```

For a USB disk, the filesystem path is:

```text
IOMAN → filesystem manager → disk descriptor → USB mass-storage block driver → USB host bus → host controller
```

On Pi 400, a disk descriptor can select `fatfm` and a USB mass-storage block driver, in the same way the current `/dd` descriptor selects `fatfm` and `sdpi`. On ports using RBF, the descriptor selects the RBF file manager `rbf` (on the 32-bit ports the module of the file `rbf32`) and the USB block driver, just as the x86 disk path pairs `rbf` with `rbata`. Partition selection and filesystem policy stay in the filesystem manager/descriptor; USB MSC handles USB mass-storage transport and block requests.

For a keyboard, the USB HID class supplies characters through a Q9 character driver selected by an SCF descriptor. In the Pi 400 profile, `/term` selects `scpicns`, whose input binding is `usbhost`. SCF continues to own line editing and terminal behavior. A USB keyboard must not become part of the filesystem or host-controller driver API.

The Pi 400's USB CDC device role is separate. `usbdev` exposes the Q9 console as a USB CDC gadget through the DWC2 peripheral controller. It is not part of the USB host bus and does not provide access to disks attached as USB hosts.

## Module responsibilities

### USB host/bus service

One resident host/bus service owns enumeration, device and interface state, hubs, endpoint scheduling, and attachment/detachment. It provides class drivers with operations to claim an interface, issue control requests, submit/complete endpoint transfers, and release resources. Handles must identify a device/interface and become invalid on disconnect.

This is a justified Q9 module boundary: HID and mass-storage class drivers need to share one host controller, bus state, and device lifetime. It is not a wrapper around shared source. Use the project's supported native driver/service ABI; add a USB-specific service contract rather than teaching IOMAN, SCF, or filesystem managers USB protocol.

### Host-controller driver

The xHCI implementation handles the standard xHCI register, ring, context, and transfer rules. It should remain reusable across boards with xHCI controllers. Platform code supplies MMIO access, DMA allocation and synchronization, timing, and any controller firmware/reset operation.

For Pi 400, PCIe bridge setup, VL805 firmware reset, fixed address mappings, and BCM2711 DMA constraints remain in `driver/usb/pi400/`. Those routines are not common USB code.

### USB class drivers

- **HID boot keyboard:** claims supported HID interfaces, translates reports to characters, and exposes a Q9 character input driver for SCF. The translation uses the built-in US layout or a [loaded layout](keymaps/README.md).
- **Mass storage (MSC):** claims USB mass-storage interfaces, implements Bulk-Only Transport and the needed SCSI commands, and exposes Q9 block operations (`Q9D_BLOCK_READ`, `Q9D_BLOCK_WRITE`, `Q9D_BLOCK_INFO`, and `Q9D_BLOCK_SYNC`).
- **CDC device:** remains on the USB device/peripheral side. Share Q9 CDC policy or descriptors only when another port actually uses them; keep DWC2 register and PHY setup Pi-specific.

Class code is common when it implements USB protocol/class behavior and has no board register, DMA, clock, or firmware assumptions. Compile common source directly into its owning Q9 module unless a runtime sharing requirement calls for a module boundary.

## Source organization

The intended source split is:

```text
driver/usb/
  host/                 USB bus core and shared HID report processing
  bcm/                  DWC2 CDC and OTG host transports
  xhci/                 standard xHCI controller implementation
  class/
    msc/                USB mass-storage BOT/SCSI class
    cdc/                shared CDC device policy, if reused
  pi400/
    pcie.c              BCM2711 PCIe/VL805 setup
    keyboard.c          Pi host-controller glue: MMIO, DMA, clock, module entry
```

Names can be adjusted to follow nearby project conventions, but the ownership boundaries should remain. In particular, `kernel/core` is for kernel code shared across CPU ports, not USB class or controller code.

## Current implementation and gaps

The ARM32 Zero monitor selects DWC2 host or CDC at power-up using the USB ID pin.
TinyUSB manages host transfers, hubs and enumeration. The adapter in `bcm/host.c`
feeds boot reports to `host/hid.c`, shared with Pi 400 and PC xHCI input.

The current Pi 400 build in `kernel/ports/arm64/tools_build_drivers.py` compiles `driver/usb/host/bus.c`, `host/hid.c`, `xhci/xhci.c`, and `pi400/keyboard.c` together into the `usbhost` driver module. The host bus currently enumerates USB2 devices/hubs and handles boot keyboards and boot mice with separate event queues; it does not expose a general interface-claim service or a mass-storage class driver.

The Pi 400's `/term` descriptor binds `usbhost` as console input, `vidpi` as output, `usbdev` as the maintenance transport, and `maintpi` as control. The separate `/t0` descriptor binds USB CDC for serial input and output; `/dd/startup` starts a second `q9sh` there, independently of the HDMI/keyboard shell. Its `/dd` descriptor binds `fatfm` to the SD-card driver `sdpi`. There is no USB disk descriptor or USB MSC driver yet.

The PC builds the same bus, HID and xHCI sources with [its PCI binding](pc_x86/usbpc.c) as `usbpc`.

The host leaves standalone storage devices addressed but unconfigured. A USB 2 device that stalls during Address Device can block the controller's command ring. For a directly connected device, xHCI disables only that port and waits up to another 500 ms for completion. If the command completes, the slot can be released, other ports can enumerate, and the next scan retries the device. If it never completes, the controller retains its DMA buffers until a successful halt. A hub child cannot trigger a reset of the upstream hub.

Run `python3 driver/usb/tests/usb_host_test.py` for timeout and DMA lifetime tests and `python3 driver/usb/tests/usb_xhci_test.py` for direct and hub input with and without a storage device on the first port.

The [host test](tests/host_test.c) exercises the
[console adapter](host/console.c). Neither production image links that adapter.


## Implementation order

1. Define and document the USB host-service contract: controller operations, interface claims, transfer lifetime, disconnect behavior, and resource ownership.
2. Separate generic USB interface enumeration from the HID boot-keyboard class. Preserve the current keyboard path through SCF while the service boundary is established.
3. Add an MSC class driver using that service and Q9's block-driver ABI. Add a USB disk descriptor selecting `fatfm` on Pi 400; allow an RBF descriptor on ports that use RBF.
4. Keep Pi PCIe/VL805/DMA glue in `pi400/`; keep standard xHCI logic and class protocols in common source.
5. Test bus enumeration and class behavior with controller-independent fixtures, then verify keyboard and USB-disk behavior on hardware. Preserve the existing DWC2 CDC-device path independently.

## Existing references

- Pi 400 console bindings: `kernel/ports/arm64/pi400/native/term.json`
- Pi 400 SD/FAT block binding: `kernel/ports/arm64/pi400/native/dd.json`
- Pi 400 USB module build composition: `kernel/ports/arm64/tools_build_drivers.py`
- Native block operations and USB service ABI: `include/q9driver.h`
- ARM64 block descriptor format: `tools/q9build/device_descriptor.py`
- x86 RBF/ATA pairing: `driver/block/ata/` and `manager/rbf/rbf_common/`
