# tkvirt — QEMU virt ARM64 ticker

An independent Q9 ARM64 system module (`Sys`, supervisor/reentrant), with
one permanent link while the kernel uses it. It owns GICv2 setup and the
nonsecure physical timer (PPI 30) on the single-CPU QEMU `virt` platform.
It is built into `build/modules/tkvirt.mod` by the ARM64 build and supplied
alongside the kernel and user modules by the boot loader. The kernel does
not link this C source into its own image.

Its EL1 entry accepts a requested tick rate and a kernel-owned operations
block, defined by `kernel/kernel_arm64/system.h`. It supplies acknowledge,
end-of-interrupt, absolute-deadline arm and stop operations. There is no
private mutable module storage; timer deadlines and scheduler state belong
to the kernel. The current kernel requests 100 Hz.

The kernel validates and links `tkvirt`, calls its entry, then arms its
first tick before entering EL0. Timer interrupts advance the clock, catch up
ticks delayed by kernel work, wake sleepers and preempt user processes.
Kernel services remain non-preemptible. Idle EL1 code unmasks IRQ only while
waiting; its IRQ returns to the interrupted kernel context.

`mdir -e` lists `tkvirt` as a system module with link count 1. It cannot be
forked as a user program. Missing/corrupted ticker modules stop startup;
there is no silent polling fallback. The launcher explicitly selects
`virt,gic-version=2`, Cortex-A72, one CPU, TCG. GICv3, SMP and other boards
need their own module/platform support.

This is the draft Q9 ARM64 system-module interface, not an implementation
of an existing OS-9/ARM binary driver ABI.

References: [QEMU virt platform](https://www.qemu.org/docs/master/system/arm/virt.html),
[QEMU virt source](https://github.com/qemu/qemu/blob/master/hw/arm/virt.c),
[Arm GIC architecture](https://documentation-service.arm.com/static/5f8ff21df86e16515cdbfafe).
