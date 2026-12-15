/* DWC2 transport. TinyUSB handles hubs, enumeration and interrupt transfers.
 * Use the same HID report state and WinMan events as the xHCI host. */
#include "tusb.h"
#include "host.h"
#include "host/hcd.h"
#include "../host/usb.h"

static struct q9_usb_bus bus;
_Static_assert(CFG_TUH_HID <= Q9_USB_DEVICES, "one slot per HID interface");

static struct q9_usb_device *lookup(uint8_t addr, uint8_t idx)
{
    for (unsigned i = 0; i < CFG_TUH_HID; ++i) {
        struct q9_usb_device *d = &bus.devices[i];
        if (d->handle == addr && d->port == idx) return d;
    }
    return NULL;
}

void tuh_hid_mount_cb(uint8_t addr, uint8_t idx, const uint8_t *desc, uint16_t length)
{
    (void)desc;
    (void)length;
    unsigned protocol = tuh_hid_interface_protocol(addr, idx);
    if (protocol != HID_ITF_PROTOCOL_KEYBOARD && protocol != HID_ITF_PROTOCOL_MOUSE) return;
    struct q9_usb_device *d = lookup(0, 0);
    if (!d) return;
    d->handle = addr;
    d->port = idx;
    d->keyboards = protocol == HID_ITF_PROTOCOL_KEYBOARD;
    if (!d->keyboards) q9_usb_mouse_attach(&bus);
}

void tuh_hid_umount_cb(uint8_t addr, uint8_t idx)
{
    struct q9_usb_device *d = lookup(addr, idx);
    if (!d) return;
    if (!d->keyboards) q9_usb_mouse_detach(&bus, &d->mouse);
    *d = (struct q9_usb_device){0};
}

void tuh_hid_report_received_cb(uint8_t addr, uint8_t idx, const uint8_t *report, uint16_t length)
{
    struct q9_usb_device *d = lookup(addr, idx);
    if (!d) return;
    if (d->keyboards)
        q9_usb_keyboard_report(&bus, d->keyboard, report, length, tusb_time_millis_api());
    else
        q9_usb_mouse_report(&bus, &d->mouse, report, length);
}

int q9_pi_host_start(void)
{
    bus.window_keys = 1;
#ifndef Q9_USB_HOST_SPEED
#define Q9_USB_HOST_SPEED TUSB_SPEED_HIGH
#endif
    const tusb_rhport_init_t config = {.role = TUSB_ROLE_HOST, .speed = Q9_USB_HOST_SPEED};
    if (!tusb_init(0, &config)) return 0;
    /* The adapter can already have a powered hub. Core reset clears
     * connect-change, so seed enumeration if no edge remains pending. */
    volatile uint32_t *port = (void *)(USB_OTG_GLOBAL_BASE + 0x440);
    if ((*port & 3U) == 1 && hcd_port_connect_status(0))
        hcd_event_device_attach(0, false);
    return 1;
}

void q9_pi_host_poll(void)
{
#ifdef Q9_USB_HOST_POLL_REQUIRED
    if (Q9_USB_HOST_POLL_REQUIRED) tusb_int_handler(0, false);
#else
    tusb_int_handler(0, false);
#endif
    tuh_task_ext(0, false);
    uint32_t now = tusb_time_millis_api();
    for (unsigned i = 0; i < CFG_TUH_HID; ++i) {
        struct q9_usb_device *d = &bus.devices[i];
        if (!d->handle) continue;
        if (d->keyboards) q9_usb_keyboard_repeat(&bus, d->keyboard, now);
        if (tuh_hid_receive_ready(d->handle, d->port))
            tuh_hid_receive_report(d->handle, d->port);
    }
}

struct q9_pi_host_status q9_pi_host_status(void)
{
    struct q9_pi_host_status s = {0};
    for (unsigned addr = 1; addr <= CFG_TUH_DEVICE_MAX + CFG_TUH_HUB; ++addr) {
        if (!tuh_mounted(addr)) continue;
        if (addr > CFG_TUH_DEVICE_MAX) ++s.hubs;
        else ++s.devices;
    }
    for (unsigned i = 0; i < CFG_TUH_HID; ++i) {
        if (!bus.devices[i].handle) continue;
        if (bus.devices[i].keyboards) ++s.keyboards;
        else ++s.mice;
    }
    return s;
}

unsigned q9_pi_host_devices(void)
{
    unsigned count = 0;
    for (unsigned i = 0; i < CFG_TUH_HID; ++i) count += !!bus.devices[i].handle;
    return count;
}
int q9_pi_host_key(void) { return q9_usb_getchar(&bus); }
int64_t q9_pi_host_mouse(void) { return q9_usb_mouse_event(&bus); }
