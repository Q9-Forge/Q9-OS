# rtvirt

Native ARM64 system module for QEMU virt's PL031 RTC at 0x09010000.
It reads/writes unsigned UTC epoch seconds through RTC interface ABI 1;
state and software time belong to the kernel. Peripheral IDs are checked,
RTC alarms/interrupts stay disabled, and there is no dependency on DriveWire.
The init rtc field selects this module. B_NOCLOCK leaves initialization to
F_STIME; an empty rtc name allows a software-only clock.

QEMU's virt map and PL031 implementation define the hardware interface:
https://github.com/qemu/qemu/blob/master/hw/arm/virt.c
https://github.com/qemu/qemu/blob/master/hw/rtc/pl031.c
