/* PC binding for the shared polled USB host. Q9/i386 uses identity-mapped,
 * cache-coherent RAM. All DMA buffers live in the private driver instance. */
#include "pci_config.h"
#include "q9driver.h"
#include "../xhci/xhci.h"
#include "../xhci/dma_pool.h"

static struct q9_xhci hc;
static struct q9_usb_bus bus;
static uintptr_t mmio;
static unsigned ready;
static uint32_t cycles_ms;
static uint64_t epoch;

#include "pc_clock.h"

#if defined(__x86_64__)
#include "../../input/pc_ps2.h"
static struct q9_ps2_keyboard ps2;
static unsigned ps2_ready;

static int ps2_wait(uint8_t mask, uint8_t expected)
{
    uint64_t start = pc_cycles();
    do {
        uint8_t status = inb(0x64);
        if (status == 0xff) return 0;
        if ((status & mask) == expected) return 1;
        __asm__ volatile("pause");
    } while (pc_cycles() - start < 20ULL * cycles_ms);
    return 0;
}

static int ps2_start(void)
{
    uint8_t status = inb(0x64);
    if (status == 0xff) return 0;
    /* Discard pending firmware input before reading the controller byte. */
    for (unsigned i = 0; (status & 1) && i < 16; ++i) {
        (void)inb(0x60);
        status = inb(0x64);
    }
    if ((status & 1) || !ps2_wait(2, 0)) return 0;
    outb(0x64, 0x20);
    if (!ps2_wait(1, 1)) return 0;
    status = inb(0x64);
    uint8_t config = inb(0x60);
    if (status & 0xe0) return 0;
    /* Enable polled first-port input and translate set 2 to set 1. */
    uint8_t wanted = (config | 0x40u) & ~0x11u;
    if (wanted == config) return 1;
    if (!ps2_wait(2, 0)) return 0;
    outb(0x64, 0x60);
    if (!ps2_wait(2, 0)) return 0;
    outb(0x60, wanted);
    return 1;
}
#endif

static uint32_t millis(void *ctx)
{
    (void)ctx;
    uint64_t delta = pc_cycles() - epoch;
    uint32_t hi = (delta >> 32) % cycles_ms, lo = delta;
    __asm__("divl %2" : "+a"(lo), "+d"(hi) : "rm"(cycles_ms));
    return lo;
}
static void delay(void *ctx, unsigned ms)
{
    uint32_t start = millis(ctx);
    while (millis(ctx) - start < ms) __asm__ volatile("pause");
}
static uint32_t read32(void *ctx, unsigned offset)
{
    (void)ctx;
    if (offset >= 0x10000 || (offset & 3)) return UINT32_MAX;
    return *(volatile uint32_t *)(mmio + offset);
}
static void write32(void *ctx, unsigned offset, uint32_t value)
{
    (void)ctx;
    if (offset < 0x10000 && !(offset & 3))
        *(volatile uint32_t *)(mmio + offset) = value;
}
static void sync_dma(void *ctx, void *ptr, size_t n, int direction)
{
    (void)ctx; (void)ptr; (void)n; (void)direction;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

#define POOL_SIZE (512U * 1024)
static uint8_t arena[POOL_SIZE + 4095], used[POOL_SIZE / Q9_DMA_UNIT];
static struct q9_dma_pool dma_pool(void)
{
    uintptr_t base = ((uintptr_t)arena + 4095) & ~(uintptr_t)4095;
    return (struct q9_dma_pool){(uint8_t *)base, used, POOL_SIZE, 0};
}
static void *allocate(void *ctx, size_t size, size_t alignment, uint64_t *address)
{
    (void)ctx;
    return q9_dma_allocate(dma_pool(), size, alignment, address);
}
static void release(void *ctx, void *ptr, size_t size)
{
    (void)ctx;
    q9_dma_release(dma_pool(), ptr, size);
}

static uint32_t find_controller(void)
{
    for (unsigned device = 0; device < 32; ++device) {
        unsigned base = device << 11;
        if ((pci_config(base) & 65535) == 65535) continue;
        unsigned functions = (pci_config(base+12) & 0x800000) ? 8 : 1;
        for (unsigned fn = 0; fn < functions; ++fn) {
            unsigned a = base + (fn << 8);
            if (pci_config(a+8) >> 8 != 0x0c0330) continue;
            unsigned bar = pci_config(a+16);
            if ((bar & 7) != 0 && (bar & 7) != 4) continue;
            if ((bar & 4) && pci_config(a+20)) continue;
            if (!(bar & ~15U) || (bar & ~15U) > 0xffff0000U) continue;
            mmio = bar & ~15U;
            return a;
        }
    }
    return UINT32_MAX;
}
static int start(void)
{
    uint32_t saved = pci_port_read(0xcf8);
    unsigned a = find_controller();
    pci_select(saved);
    if (a == UINT32_MAX) return -1;
    uint32_t cmd = pci_config(a+4);
    if ((cmd & 6) != 6) {
        pci_select(0x80000000U | (a+4));
        __asm__ volatile("outw %0,%1" :: "a"((uint16_t)(cmd|6)), "d"((uint16_t)0xcfc));
    }
    int enabled = (pci_config(a+4) & 6) == 6;
    pci_select(saved);
    if (!enabled) return -1;
    struct q9_xhci_platform ops;
    ops.ctx = 0;
    ops.read32 = read32;
    ops.write32 = write32;
    ops.dma_allocate = allocate;
    ops.dma_release = release;
    ops.dma_sync = sync_dma;
    ops.millis = millis;
    ops.delay = delay;
    struct q9_usb_controller controller;
    if (q9_xhci_init(&hc, &ops, &controller)) return -1;
    if (q9_usb_init(&bus, &controller)) return -1;
    bus.window_keys = 1;
    /* Panther Point routes USB2 companions through EHCI at BIOS boot.
     * Only claim switchable ports after xHCI ownership has transferred. */
    if (pci_config(a) == 0x1e318086) {
        uint32_t mask = pci_config(a+0xd4) & 15;
        uint32_t route = pci_config(a+0xd0);
        pci_select(0x80000000U | (a+0xd0));
        __asm__ volatile("outl %0,%1" :: "a"(route|mask), "d"((uint16_t)0xcfc));
    }
    pci_select(saved);
    ready = 1;
    return 0;
}

int64_t q9a_driver_dispatch(void *data, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)data;
    if (op == Q9D_START) {
        if (ready) return 0;
#if defined(__x86_64__)
        if (ps2_ready) return 0;
#endif
        if (pc_calibrate(&epoch, &cycles_ms)) return -1;
        int error = start();
#if defined(__x86_64__)
        ps2_ready = ps2_start();
        if (ps2_ready) return 0;
#endif
        return error;
    }
    if (op == Q9D_STOP) {
        ready = 0;
#if defined(__x86_64__)
        ps2_ready = 0;
        ps2 = (struct q9_ps2_keyboard){0};
#endif
        return hc.started ? q9_xhci_shutdown(&hc) : 0;
    }
#if defined(__x86_64__)
    if (ps2_ready && op == Q9D_READ) {
        int key = q9_ps2_read(&ps2, 1);
        if (key >= 0) return key;
    }
    if (ps2_ready && !ready && op == Q9D_POLL) return millis(0);
#endif
    if (!ready) return -1;
    switch (op) {
    case Q9D_POLL: q9_usb_poll(&bus); return millis(0);
    case Q9D_READ: return q9_usb_getchar(&bus);
    case Q9D_MOUSE: return q9_usb_mouse_event(&bus);
    case Q9D_KEYMAP_SET: return q9_usb_keymap_set(&bus, (const struct q9_keymap *)a, (size_t)b);
    case Q9D_KEYMAP_GET: return q9_usb_keymap_name(&bus, (char *)a, (size_t)b);
    default: return -1;
    }
}
