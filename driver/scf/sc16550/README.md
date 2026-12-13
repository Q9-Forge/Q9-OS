# sc16550

`uart.h` implements FIFO initialization, line configuration and byte I/O
for both port I/O and MMIO. The bus bindings supply register access. The
PC binding routes interrupts and buffers incoming bytes.

This is the native Q9 C character driver for a memory-mapped 16550 UART. It
uses the same `q9a_char_init`/`q9a_char_ops` interface as the existing PL011
driver, so IOMan and SCF remain device-independent. It performs polled input
and output and needs no architecture-specific assembly or interrupt glue.

The initial descriptor targets QEMU `virt` at `0x10000000` with one-byte
register spacing, a 3.6864 MHz UART clock, and 115200 baud. The driver itself
accepts its MMIO base and register spacing from the descriptor; the IRQ field
is unused because this implementation polls RX and TX. It is built for RV64 as
part of `kernel/kernel_riscv64/build.sh`.
