#include "usb_register.h"

static int probe(void *context, const struct q9_usb_controller *hc, unsigned handle,
                 const uint8_t *device, const uint8_t *config, size_t length)
{
    struct q9_bt_usb_registration *registration = context;
    if (registration->host.handle || !hc->bulk_endpoint) return 0;
    for (size_t offset = 9; offset < length; offset += config[offset]) {
        const uint8_t *desc = config + offset;
        if (length - offset < 2 || desc[0] < 2 || desc[0] > length - offset) return -1;
        if (desc[1] != 4) continue;
        if (desc[0] < 9) return -1;
        if (desc[3] || desc[5] != 0xe0 || desc[6] != 1 || desc[7] != 1) continue;
        struct q9_bt_usb_interface interface;
        if (q9_bt_usb_hci_interface(&interface, config, length, desc[2]) != 1) return -1;
        const int wireless_device = device[4] == 0xe0 && device[5] == 1 && device[6] == 1;
        /* The original Apple CSR module accepts device-recipient HCI commands. */
        const int apple_csr = device[8] == 0xac && device[9] == 0x05 &&
                              device[10] == 0x06 && device[11] == 0x82;
        registration->host = (struct q9_bt_usb_host){hc, handle, !wireless_device && !apple_csr};
        struct q9_bt_usb_hci_io io;
        if (q9_bt_usb_host_bind(&registration->host, &interface, &io) ||
            q9_bt_usb_hci_init(&registration->transport, &interface, &io, &registration->sink)) {
            registration->host.handle = 0;
            return -1;
        }
        return 1;
    }
    return 0;
}

static int ready(void *context, unsigned handle)
{
    struct q9_bt_usb_registration *registration = context;
    if (handle != registration->host.handle) return -1;
    if (registration->lifetime == UINT32_MAX) return -1;
    registration->transport.lifetime = ++registration->lifetime;
    registration->ready = 1;
    return 0;
}

static void stop(void *context, unsigned handle)
{
    struct q9_bt_usb_registration *registration = context;
    if (handle == registration->host.handle) registration->ready = 0;
}

static void release(void *context, unsigned handle)
{
    struct q9_bt_usb_registration *registration = context;
    if (handle != registration->host.handle) return;
    registration->ready = 0;
    registration->transport = (struct q9_bt_usb_hci){0};
    registration->host.handle = 0;
}

int q9_bt_usb_register(struct q9_bt_usb_registration *registration, struct q9_usb_bus *bus,
                       const struct q9_bt_usb_hci_sink *sink)
{
    if (!registration || !sink || !sink->event || !sink->acl) return -1;
    const struct q9_usb_class callbacks = {registration, probe, ready, stop, release};
    if (q9_usb_register_class(bus, &callbacks)) return -1;
    *registration = (struct q9_bt_usb_registration){.sink = *sink};
    return 0;
}
