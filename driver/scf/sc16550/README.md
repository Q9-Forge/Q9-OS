# SC16550 serial driver

The Dell and RV64 images compile [the same driver](sc16550.c). It implements
the [SCF character interface](../../../include/q9char.h), calculates the
baud divisor, and owns byte I/O and the optional interrupt receive queue.
[UART register operations](uart.h) also serve the RV64 bootstrap console.

| Binding | Configuration | Input |
| --- | --- | --- |
| [MMIO](mmio.h) | The [RV64 descriptor](desc/term.json) supplies the base, stride, clock and baud. A missing stride defaults to one byte. | Poll the receive register. |
| [PC port I/O](../../../kernel/ports/x86/port/uart_bus.h) | COM1 defaults to IRQ4 and COM2 to IRQ3. The default line speed is 115200 baud. | Drain the FIFO on interrupts and on reads. Poll if IRQ registration fails. |

The x86 image uses the [SCF adapter](../../../manager/scf/scf_common/char_adapter.c)
to preserve the 32-bit module interface. RV64 calls the driver directly.
The driver keeps its state per device. Closing the final path disables
receive interrupts and unregisters the handler.

## Build and test

Run from the Q9-OS root. The first command builds just the x86 module.
The RV64 image includes the driver in its boot stream.

```sh
sh tools/image/x86/build_char.sh sc16550
sh kernel/ports/riscv64/build.sh
sh manager/tests/run_shared_io_tests.sh
sh tools/image/x86/test_x86_image.sh
```

The [host tests](tests/uart_test.c) exercise MMIO spacing, byte values,
non-consuming readiness, queue overflow, wraparound and interrupt shutdown.
