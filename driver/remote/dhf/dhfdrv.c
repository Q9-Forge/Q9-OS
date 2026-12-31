/* ARM64 adapter for the existing DHF byte-register protocol. */
#include "dhf_transfer.h"
#include "io.h"

struct state {
    volatile uint8_t *registers;
    struct q9_dhf_bus bus;
};

static uint8_t read_byte(void *context, unsigned int offset) {
    struct state *s = context;
    return s->registers[offset];
}

static void write_byte(void *context, unsigned int offset, uint8_t value) {
    struct state *s = context;
    __asm__ volatile("dmb sy" ::: "memory");
    s->registers[offset] = value;
    __asm__ volatile("dmb sy" ::: "memory");
}

static int command(void *context, unsigned char block[40]) {
    struct state *s = context;
    if (s->registers[0] >= 2) {
        for (unsigned int offset = 32; offset < 40; offset++)
            write_byte(s, offset, block[offset]);
    } else {
        for (unsigned int offset = 32; offset < 40; offset++)
            if (block[offset])
                return -225;
    }
    return q9_dhf_transfer(&s->bus, block);
}

/* The IOMan transport ABI also serves byte-stream drivers. */
static int begin(void *context) {
    (void)context;
    return -1;
}
static int write_data(void *context, const void *data, unsigned int size) {
    (void)context;
    (void)data;
    (void)size;
    return -1;
}
static int write_pair(void *context, const void *a, unsigned int n,
                      const void *b, unsigned int m) {
    (void)context;
    (void)a;
    (void)n;
    (void)b;
    (void)m;
    return -1;
}
static int read_data(void *context, void *data, unsigned int size) {
    (void)context;
    (void)data;
    (void)size;
    return -1;
}
static void abort_stream(void *context) { (void)context; }
static int stop_transport(void *context) { (void)context; return 0; }
static int interrupt(void *context, uint32_t irq) {
    (void)context;
    (void)irq;
    return 0;
}

int q9a_dhfdrv_start(void *context, size_t size,
                     const struct q9a_device_config *config,
                     struct q9a_dwio_ops *ops) {
    if (!context || !config || !ops || size < sizeof(struct state) ||
        !config->port)
        return -225;
    struct state *s = context;
    s->registers = (volatile uint8_t *)(uintptr_t)config->port;
    s->bus.context = s;
    s->bus.read_byte = read_byte;
    s->bus.write_byte = write_byte;
    if (s->registers[0] < 1 || s->registers[0] > 2)
        return -246;
    ops->abi = Q9A_DWIO_ABI;
    ops->state = s;
    ops->begin = begin;
    ops->read = read_data;
    ops->write = write_data;
    ops->writev = write_pair;
    ops->abort = abort_stream;
    ops->set_wait = 0;
    ops->interrupt = interrupt;
    ops->dhf_version = s->registers[0];
    ops->dhf_command = command;
    if(config->mode&Q9A_DWIO_WANT_STOP) ops->stop=stop_transport;
    return 0;
}
