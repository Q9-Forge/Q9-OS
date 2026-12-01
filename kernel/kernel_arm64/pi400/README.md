# Q9 on a Raspberry Pi 400 Linux host

This launcher runs the existing Q9 ARM64 virt target under Linux/KVM on a
64-bit Pi 400. Q9's EL1 kernel and EL0 commands execute on the Pi's CPU;
Linux/QEMU supply the virtual hardware. This is not a standalone Pi boot port.
Linux continues to own HDMI, keyboard, networking and the USB serial gadget.

On the Pi install qemu-system-arm and ensure your account can read/write
/dev/kvm. Copy a matching q9boot.elf and run.sh into the same directory.

On the build host, build Q9 and provision its disk command share:

```sh
Q9A_MMU=identity sh kernel/kernel_arm64/build.sh
python3 kernel/kernel_arm64/system_image.py kernel/kernel_arm64/build kernel/kernel_arm64/build/rfm-share
Q9A_DRIVEWIRE_BIND=<build-host-LAN-IP> sh kernel/kernel_arm64/pi400/serve.sh
```

On the Pi:

```sh
Q9A_DRIVEWIRE_HOST=<build-host-LAN-IP> sh run.sh
```

The default dedicated DriveWire port is 65506. Both scripts accept
Q9A_DRIVEWIRE_PORT. The server stays restricted to its configured RFM share.
Existing Q9/DriveWire sessions use their own ports and can remain running.
Use `halt` in Q9 or Ctrl-A followed by X to exit the VM and return to Linux.
The command server must stay running while Q9 accesses /dd.

The image must be built with Q9A_MMU=identity. This enables cacheable normal
RAM and device MMIO, preventing the queue corruption observed with MMU-off
RAM on the real Cortex-A72/KVM host. Resident images are user read-only;
the shared user heap is writable. This remains a shared address space, not
per-process memory isolation. The option defaults off for existing launchers.

KVM is the default and does not silently fall back. For machines without KVM,
Q9A_ACCEL=tcg explicitly selects software emulation. The guest memory, GICv2,
PL011, tkvirt, rtvirt and virtio DriveWire configuration match the tested virt
profile. GPIO, SD boot, BCM2711 native device drivers and standalone USB
support are separate work; copying this ELF into kernel8.img is unsupported.


Validation on a Pi 400 Rev 1.0 / Debian 13 aarch64 / QEMU 10.0.13 / KVM:
boot banner and shell, version/echo/date loaded through real Swift DriveWire,
process reporting, user allocation lifetimes, signal/intercept/timed waits,
and scheduler controls. Run the repeatable hardware test after staging:

```sh
python3 kernel/kernel_arm64/tests/pi400_host_test.py pi@raspberrypi.local --drivewire-host <build-host-LAN-IP>
```

SSH key authentication is required for that test; credentials do not belong
in scripts. It runs a bounded test VM and exits it via Q9 halt.
