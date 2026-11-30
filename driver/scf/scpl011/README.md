# scpl011

Lowercase ARM64 Drvr module for the QEMU `virt` PL011. IOMan initializes it
on the first I$Open that attaches a descriptor naming this driver. Port, IRQ,
baud and clock come from the [term descriptor](desc/README.md); the driver
validates the QEMU profile before touching MMIO. It configures baud/8N1/FIFOs.
The C driver exports nonblocking byte input and synchronous byte output;
SCF and IOMan provide higher-level behavior and scheduler waits. There is no
mutable module data: its device state is caller-provided. Bootstrap/fault
output remains directly available in the kernel.
