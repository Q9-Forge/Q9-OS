/* Dedicated DriveWire byte transport: QEMU virt modern virtio-console.
 * All queue/MMIO state belongs to the attachment. Failed streams retire until detach. */
#include "io.h"
#include "dwio.h"
#include "queue.h"
_Static_assert(sizeof(struct state) <= Q9A_DWIO_STATE_SIZE, "DWIO state capacity");
static void barrier(void)
{
#if defined(Q9A_RISCV64)
    __asm__ volatile("fence iorw, iorw" ::: "memory");
#else
    __asm__ volatile("dmb sy" ::: "memory");
#endif
}
static uint64_t now(void)
{
    uint64_t n;
#if defined(Q9A_RISCV64)
    __asm__ volatile("rdtime %0" : "=r"(n));
#else
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(n));
#endif
    return n;
}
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
#if defined(Q9A_RISCV64)
    q->avail_flags = 1; /* Poll used rings; do not raise an unhandled PLIC IRQ. */
#else
    q->avail_flags = 0; /* completion interrupts wake the blocked transaction */
#endif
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
        s->rx.descriptors[i].address = (uintptr_t)s->rx_buffers[i];
        s->rx.descriptors[i].length = BUFSIZE; s->rx.descriptors[i].flags = 2;
        offer(s, &s->rx, 0, i);
    }
    barrier();
    uint32_t pending=reg(s,0x60);if(pending) wr(s,0x64,pending);
#if defined(Q9A_RISCV64)
    s->interrupt_id=0;
#else
    s->interrupt_id=48U+(unsigned int)((s->mmio-s->base)/s->stride);
    uintptr_t gic=0x08000000;
    unsigned int shift=(s->interrupt_id&3U)*8;
    volatile uint32_t *priority=(void *)(gic+0x400+(s->interrupt_id&~3U));
    volatile uint32_t *target=(void *)(gic+0x800+(s->interrupt_id&~3U));
    *priority=(*priority&~(255U<<shift))|(0x80U<<shift);
    *target=(*target&~(255U<<shift))|(1U<<shift);
    volatile uint32_t *trigger=(void *)(gic+0xc00+4*(s->interrupt_id/16));
    *trigger|=2U<<((s->interrupt_id%16)*2); /* QEMU DT specifies edge-triggered SPI. */
    *(volatile uint32_t *)(gic+0x100+4*(s->interrupt_id/32))=1U<<(s->interrupt_id%32);
#endif
    barrier();s->ready=1;
    wr(s,0x70,15);wr(s,0x50,0);return 0;
fail:
    s->broken = 1; wr(s, 0x70, reg(s, 0x70) | 128); return -1;
}
static int failed(struct state *s) { s->broken = 1; return -1; }
static int wait_for(struct state *s,uint64_t deadline)
{
    if(s->broken || now()>=deadline) return -1;
#if defined(Q9A_RISCV64)
    if(s->wait) {
        uint64_t slice=now()+s->frequency/1000U;
        if(slice>deadline) slice=deadline;
        return s->wait(s->wait_context,slice);
    }
    return 0;
#else
    return s->wait?s->wait(s->wait_context,deadline):0;
#endif
}
#include "transfer.h"
static void set_wait(void *ctx,int (*wait)(void *,uint64_t),void *context)
{ struct state *s=ctx;s->wait=wait;s->wait_context=context; }
static int interrupt(void *ctx,uint32_t id)
{
#if defined(Q9A_RISCV64)
    (void)ctx;(void)id;
    return 0;
#else
    struct state *s=ctx;
    if(!s->ready || id!=s->interrupt_id) return 0;
    uint32_t pending=reg(s,0x60);if(pending) wr(s,0x64,pending);
    barrier();return 1;
#endif
}
static int begin(void *ctx)
{
    struct state *s = ctx;
    if (connect(s)) return -1;
    s->deadline = now() + s->frequency * s->timeout_ms / 1000;
    return 0;
}
static int write_data(void *ctx, const void *buffer, unsigned int count)
{ struct state *s = ctx; return transmit(s, buffer, count, 0, 0, s->deadline); }
static int write_pair(void *ctx,const void *header,unsigned int size,const void *data,unsigned int count)
{ struct state *s=ctx; return transmit(s,header,size,data,count,s->deadline); }
static int read_data(void *ctx, void *buffer, unsigned int count)
{ struct state *s = ctx; return receive(s, buffer, count, s->deadline); }
static void abort_stream(void *ctx) { ((struct state *)ctx)->broken = 1; }
static int stop_transport(void *ctx)
{
    struct state *s=ctx;
    if(!s->mmio || reg(s,4)!=2) return 0;
    /* Even failed negotiation may have installed queue addresses. */
    wr(s,0x70,0);
    barrier();
    uint64_t deadline=now()+s->frequency/10U;
    while(reg(s,0x70)) {
        if(now()>=deadline) return -250;
    }
    s->ready=0;
    return 0;
}
int q9a_dwio_start(void *ctx, size_t size, const struct q9a_device_config *config, struct q9a_dwio_ops *ops)
{
    if (size < sizeof(struct state) || (uintptr_t)ctx % 16 || !config->port ||
        !config->slots || !config->stride || config->irq || config->baud ||
        !config->timeout_ms || config->timeout_ms > 5000) return -225;
#if defined(Q9A_RISCV64)
    if (!config->clock) return -225;
#else
    if (config->port != 0x0a000000 || config->slots != 32 || config->stride != 0x200 || config->clock) return -225;
#endif
    unsigned char *p = ctx; for (size_t i = 0; i < sizeof(struct state); i++) p[i] = 0;
    struct state *s = ctx;
    s->base = (uintptr_t)config->port; s->slots = config->slots; s->stride = config->stride; s->timeout_ms = config->timeout_ms;
#if defined(Q9A_RISCV64)
    s->frequency=config->clock;
#else
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(s->frequency));
#endif
    ops->dhf_version = 0; ops->dhf_command = 0; ops->abi = Q9A_DWIO_ABI; ops->state = s; ops->begin = begin; ops->write = write_data; ops->writev=write_pair; ops->set_wait=set_wait; ops->interrupt=interrupt; ops->read = read_data; ops->abort = abort_stream;
    if(config->mode&Q9A_DWIO_WANT_STOP) ops->stop=stop_transport;
    return 0;
}
