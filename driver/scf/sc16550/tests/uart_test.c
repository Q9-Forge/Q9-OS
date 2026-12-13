#include <assert.h>
#ifdef TEST_IRQ
#define Q9_UART_BUS "tests/bus.h"
#endif
#include "../sc16550.c"

int main(void)
{
    uint8_t registers[32] = {0};
    struct uart_state state = {0};
    struct q9a_device_config cfg = {.port = (uintptr_t)registers, .stride = 4,
                                    .clock = 3686400, .baud = 115200};
    struct q9a_char_ops ops;
    void (*stop_driver)(void *) = 0;
    struct q9a_device_environment env = {.terminate = &stop_driver};
    assert(q9a_16550_start(&state, sizeof state - 1, &cfg, &ops, &env) == -225);
    assert(!q9a_16550_start(&state, sizeof state, &cfg, &ops, &env));
    assert(ops.abi == Q9A_IO_ABI && ops.read(ops.state) == Q9A_IO_AGAIN);
    assert(!ops.control(ops.state, Q9A_SS_READY));
#ifdef TEST_IRQ
    assert(stop_driver && state.bus.enabled && state.bus.connected);
    assert(q9_uart_interrupt(&state) == 0xb0);
    for (unsigned i = 0; i < 8; ++i) state.bus.bytes[i] = 10 + i;
    state.bus.count = 5;
    assert(!q9_uart_interrupt(&state) && state.bus.next == 5);
    assert(ops.control(ops.state, Q9A_SS_READY) == 3);
    assert(ops.read(ops.state) == 10 && ops.read(ops.state) == 11);
    state.bus.count = 7;
    assert(ops.read(ops.state) == 12); /* bytes 13 and 14 were dropped */
    assert(ops.read(ops.state) == 15 && ops.read(ops.state) == 16);
    assert(ops.read(ops.state) == Q9A_IO_AGAIN);
    stop_driver(ops.state);
    assert(!state.bus.connected && !lock);
#else
    assert(!stop_driver && registers[0] == 2 && registers[12] == 3);
    registers[20] = LSR_DR | LSR_THRE;
    registers[0] = 255;
    assert(ops.control(ops.state, Q9A_SS_READY) == 1 && ops.read(ops.state) == 255);
    ops.write(ops.state, 42);
    assert(registers[0] == 42);
    cfg.port = UINTPTR_MAX - 4;
    assert(q9a_16550_start(&state, sizeof state, &cfg, &ops, &env) == -225);
#endif
    return 0;
}
