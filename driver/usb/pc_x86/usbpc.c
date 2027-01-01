/* PC binding for the shared polled USB host. Q9/i386 uses identity-mapped,
 * cache-coherent RAM. All DMA buffers live in the private driver instance. */
#include "pci_config.h"
#include "q9driver.h"
#include "../xhci/xhci.h"
#include "../xhci/dma_pool.h"
#include "../../bluetooth/usb_register.h"
#include "../../bluetooth/usb_port.h"
#include "../../bluetooth/usb_proxy.h"
#include "uhci.h"

static struct q9_xhci hc;
static struct q9_usb_bus bus;
static struct q9_bt_usb_registration bluetooth;
static struct q9_bt_usb_port bluetooth_port;
static struct q9_hid_keyboard bluetooth_keys;
static struct q9_hid_mouse bluetooth_mouse;
static unsigned bluetooth_mouse_attached;
static uintptr_t mmio;
static unsigned ready, using_uhci;
static uint32_t cycles_ms;
static uint64_t epoch;

#include "pc_clock.h"

static void release_mouse(void)
{
    if (bluetooth_mouse_attached) q9_hid_mouse_detach(&bus.input, &bluetooth_mouse);
    bluetooth_mouse_attached = 0;
}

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
static int start_bus(const struct q9_usb_controller *controller)
{
    if (q9_usb_init(&bus, controller)) return -1;
    /* Bind using the live addresses within the relocated private image. */
    volatile struct q9_bt_usb_hci_sink binding;
    binding.context = &bluetooth_port;
    binding.event = q9_bt_usb_port_event;
    binding.acl = q9_bt_usb_port_acl;
    const struct q9_bt_usb_hci_sink sink = binding;
    if (q9_bt_usb_register(&bluetooth, &bus, &sink)) return -1;
    bus.input.window_keys = 1;
    return 0;
}

static int start(void)
{
    uint32_t saved = pci_port_read(0xcf8);
    unsigned a = find_controller();
    pci_select(saved);
    if (pc_calibrate(&epoch, &cycles_ms)) return -1;
    struct q9_usb_controller controller;
    if (a == UINT32_MAX) {
        if (q9_pc_uhci_start(&controller, millis, delay)) return -1;
        using_uhci = 1;
        if (start_bus(&controller)) {
            if (!q9_pc_uhci_stop()) using_uhci = 0;
            return -1;
        }
        ready = 1;
        return 0;
    }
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
    if (q9_xhci_init(&hc, &ops, &controller)) return -1;
    if (start_bus(&controller)) {
        (void)q9_xhci_shutdown(&hc);
        return -1;
    }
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
    if (op == Q9D_START) return ready ? 0 : start();
    if (op == Q9D_STOP) {
        release_mouse();
        (void)q9_bt_usb_port_control(&bluetooth_port, NULL, Q9_BT_USB_UNBIND, 0);
        if (ready) q9_usb_shutdown(&bus);
        ready = 0;
        if (using_uhci) {
            int result = q9_pc_uhci_stop();
            if (!result) using_uhci = 0;
            return result;
        }
        return hc.started ? q9_xhci_shutdown(&hc) : 0;
    }
    if (!ready) return -1;
    switch (op) {
    case Q9D_BT_USB_TRANSPORT:
        if (a == Q9_BT_USB_MOUSE) {
            if (!bluetooth_port.client.event || !b) return -1;
            if (!bluetooth_mouse_attached) {
                q9_hid_mouse_attach(&bus.input, &bluetooth_mouse);
                bluetooth_mouse_attached = 1;
            }
            const uint8_t *report = (const void *)b;
            q9_hid_mouse_report(&bus.input, &bluetooth_mouse, report[0], report[1], report[2], report[3]);
            return 0;
        }
        if (a == Q9_BT_USB_RELEASE_MOUSE || a == Q9_BT_USB_UNBIND) release_mouse();
        if (a == Q9_BT_USB_RELEASE_MOUSE) return 0;
        if (a == Q9_BT_USB_KEYBOARD) {
            if (!bluetooth_port.client.event || !b) return -1;
            q9_hid_keyboard_report(&bus.input, &bluetooth_keys, (const uint8_t *)b, millis(0));
            return 0;
        }
        if (a == Q9_BT_USB_RELEASE_KEYS || a == Q9_BT_USB_UNBIND)
            bluetooth_keys = (struct q9_hid_keyboard){0};
        if (a == Q9_BT_USB_RELEASE_KEYS) return 0;
        if (a == Q9_BT_USB_ACTIVATE_PROXY) {
            if (!bluetooth_port.client.event || bus.polling) return -1;
            if (bluetooth.ready) return 0;
            for (unsigned i = 0; i < Q9_USB_DEVICES; ++i) {
                int result = q9_bt_usb_request_hci(&bus.hc, &bus.devices[i]);
                if (result) return result;
            }
            return 0;
        }
        return q9_bt_usb_port_control(&bluetooth_port, bluetooth.ready ? &bluetooth.transport : NULL, a, b);
    case Q9D_POLL: {
        q9_usb_poll(&bus);
        uint32_t now = millis(0);
        q9_hid_keyboard_repeat(&bus.input, &bluetooth_keys, now);
        return now;
    }
    case Q9D_READ: return q9_usb_getchar(&bus);
    case Q9D_MOUSE: return q9_usb_mouse_event(&bus);
    case Q9D_KEYMAP_SET: return q9_usb_keymap_set(&bus, (const struct q9_keymap *)a, (size_t)b);
    case Q9D_KEYMAP_GET: return q9_usb_keymap_name(&bus, (char *)a, (size_t)b);
    default: return -1;
    }
}
