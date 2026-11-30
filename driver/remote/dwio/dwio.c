/* Dedicated DriveWire byte transport: QEMU virt modern virtio-console.
 * All queue/MMIO state belongs to the caller. Failed streams retire until reboot. */
#include "io.h"
#include "dwio.h"
#define QSIZE 8
#define BUFSIZE 512
struct descriptor { uint64_t address; uint32_t length; uint16_t flags, next; };
struct used_entry { uint32_t id, length; };
struct queue {
    struct descriptor descriptors[QSIZE] __attribute__((aligned(16)));
    volatile uint16_t avail_flags, avail_index, available[QSIZE], used_event;
    volatile uint16_t used_flags __attribute__((aligned(4))), used_index;
    volatile struct used_entry used[QSIZE];
    volatile uint16_t avail_event;
    uint16_t seen;
    unsigned char buffers[QSIZE][BUFSIZE];
};
struct state {
    uintptr_t mmio;
    uint64_t frequency;
    unsigned int ready, broken, rx_offset, rx_length, rx_id;
    struct queue rx, tx;
    uintptr_t base;
    uint64_t deadline;
    unsigned int timeout_ms, slots, stride;
};
_Static_assert(sizeof(struct state) <= Q9A_DWIO_STATE_SIZE, "DWIO state capacity");
static void barrier(void) { __asm__ volatile("dmb sy" ::: "memory"); }
static uint64_t now(void) { uint64_t n; __asm__ volatile("mrs %0, cntpct_el0" : "=r"(n)); return n; }
static uint32_t reg(struct state *s, unsigned int off) { return *(volatile uint32_t *)(s->mmio + off); }
static void wr(struct state *s, unsigned int off, uint32_t n) { *(volatile uint32_t *)(s->mmio + off) = n; }
static void address(struct state *s, unsigned int off, uintptr_t a) { wr(s, off, (uint32_t)a); wr(s, off + 4, (uint32_t)(a >> 32)); }
static void offer(struct state *s, struct queue *q, unsigned int queue, unsigned int id)
{
    q->available[q->avail_index % QSIZE] = (uint16_t)id;
    barrier(); q->avail_index++; barrier(); wr(s, 0x50, queue);
}
static int setup_queue(struct state *s, struct queue *q, unsigned int number)
{
    wr(s, 0x30, number);
    if (reg(s, 0x34) < QSIZE || reg(s, 0x44)) return -1;
    wr(s, 0x38, QSIZE);
    address(s, 0x80, (uintptr_t)q->descriptors);
    address(s, 0x90, (uintptr_t)&q->avail_flags);
    address(s, 0xa0, (uintptr_t)&q->used_flags);
    q->avail_flags = 1; /* no queue interrupts; polled during bounded transactions */
    wr(s, 0x44, 1); return 0;
}
static int connect(struct state *s)
{
    if (s->broken) return -1;
    if (s->ready) return 0;
    for (uintptr_t a = s->base; a < s->base + s->slots*s->stride; a += s->stride) {
        s->mmio = a;
        if (reg(s, 0) == 0x74726976 && reg(s, 8) == 3) break;
        s->mmio = 0;
    }
    if (!s->mmio) return -1;
    if (reg(s, 4) != 2) { s->broken = 1; return -1; }
    wr(s, 0x70, 0); barrier();
    wr(s, 0x70, 1); wr(s, 0x70, 3);
    wr(s, 0x14, 1); if (!(reg(s, 0x10) & 1)) goto fail;
    wr(s, 0x24, 0); wr(s, 0x20, 0);
    wr(s, 0x24, 1); wr(s, 0x20, 1); /* VERSION_1 only */
    wr(s, 0x70, 11); if (!(reg(s, 0x70) & 8)) goto fail;
    if (setup_queue(s, &s->rx, 0) || setup_queue(s, &s->tx, 1)) goto fail;
    for (unsigned int i = 0; i < QSIZE; i++) {
        s->rx.descriptors[i].address = (uintptr_t)s->rx.buffers[i];
        s->rx.descriptors[i].length = BUFSIZE; s->rx.descriptors[i].flags = 2;
        offer(s, &s->rx, 0, i);
    }
    barrier(); wr(s, 0x70, 15); wr(s, 0x50, 0);
    s->ready = 1; return 0;
fail:
    s->broken = 1; wr(s, 0x70, reg(s, 0x70) | 128); return -1;
}
static int failed(struct state *s) { s->broken = 1; return -1; }
static int transmit(struct state *s, const unsigned char *p, unsigned int size, uint64_t deadline)
{
    if (size > BUFSIZE) return failed(s);
    for (unsigned int i = 0; i < size; i++) s->tx.buffers[0][i] = p[i];
    s->tx.descriptors[0].address = (uintptr_t)s->tx.buffers[0];
    s->tx.descriptors[0].length = size;
    offer(s, &s->tx, 1, 0);
    while (s->tx.used_index == s->tx.seen) { if (now() >= deadline) return failed(s); }
    barrier();
    if (s->tx.used[s->tx.seen % QSIZE].id != 0) return failed(s);
    s->tx.seen++; return 0;
}
static int receive(struct state *s, unsigned char *p, unsigned int count, uint64_t deadline)
{
    while (count) {
        if (s->rx_offset == s->rx_length) {
            if (s->rx_length) offer(s, &s->rx, 0, s->rx_id);
            s->rx_length = s->rx_offset = 0;
            while (s->rx.used_index == s->rx.seen) { if (now() >= deadline) return failed(s); }
            barrier();
            s->rx_id = s->rx.used[s->rx.seen % QSIZE].id;
            s->rx_length = s->rx.used[s->rx.seen % QSIZE].length; s->rx.seen++;
            if (s->rx_id >= QSIZE || !s->rx_length || s->rx_length > BUFSIZE) return failed(s);
        }
        *p++ = s->rx.buffers[s->rx_id][s->rx_offset++]; count--;
    }
    return 0;
}
static int begin(void *ctx)
{
    struct state *s = ctx;
    if (connect(s)) return -1;
    s->deadline = now() + s->frequency * s->timeout_ms / 1000;
    return 0;
}
static int write_data(void *ctx, const void *buffer, unsigned int count)
{ struct state *s = ctx; return transmit(s, buffer, count, s->deadline); }
static int read_data(void *ctx, void *buffer, unsigned int count)
{ struct state *s = ctx; return receive(s, buffer, count, s->deadline); }
static void abort_stream(void *ctx) { ((struct state *)ctx)->broken = 1; }
int q9a_dwio_start(void *ctx, size_t size, const struct q9a_device_config *config, struct q9a_dwio_ops *ops)
{
    if (size < sizeof(struct state) || (uintptr_t)ctx % 16 || config->port != 0x0a000000 ||
        config->slots != 32 || config->stride != 0x200 || config->irq || config->baud || config->clock ||
        !config->timeout_ms || config->timeout_ms > 5000) return -225;
    unsigned char *p = ctx; for (size_t i = 0; i < sizeof(struct state); i++) p[i] = 0;
    struct state *s = ctx;
    s->base = (uintptr_t)config->port; s->slots = config->slots; s->stride = config->stride; s->timeout_ms = config->timeout_ms;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(s->frequency));
    ops->abi = Q9A_DWIO_ABI; ops->state = s; ops->begin = begin; ops->write = write_data; ops->read = read_data; ops->abort = abort_stream;
    return 0;
}
