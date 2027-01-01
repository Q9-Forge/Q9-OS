#include "usb_host.h"

static int command(void *context, uint8_t interface, const void *data, size_t size)
{
    struct q9_bt_usb_host *host = context;
    const struct q9_usb_controller *hc = host->controller;
    const struct q9_usb_setup setup = {
        .type = host->composite ? 0x21 : 0x20,
        .index = host->composite ? interface : 0,
        .length = (uint16_t)size
    };
    /* The generic controller takes a writable buffer for IN and OUT.
     * Keep the HCI client's command bytes const. */
    uint8_t buffer[258];
    if (size > sizeof(buffer)) return -1;
    for (size_t i = 0; i < size; ++i) buffer[i] = ((const uint8_t *)data)[i];
    unsigned actual = 0;
    int status = hc->control(hc->ctx, host->handle, &setup, buffer, &actual);
    return !status && actual == size ? 0 : -1;
}

static int submit(void *context, uint8_t address, void *data, size_t size)
{
    const struct q9_bt_usb_host *host = context;
    return host->controller->submit(host->controller->ctx, host->handle, address, data, size);
}

static int complete(void *context, uint8_t address, size_t *size)
{
    const struct q9_bt_usb_host *host = context;
    unsigned actual = 0;
    int status = host->controller->complete(host->controller->ctx, host->handle, address, &actual);
    *size = actual;
    return status;
}

int q9_bt_usb_host_bind(struct q9_bt_usb_host *host, const struct q9_bt_usb_interface *interface,
                       struct q9_bt_usb_hci_io *io)
{
    if (!host || !host->controller || !host->handle || !interface || !io) return -1;
    const struct q9_usb_controller *hc = host->controller;
    if (!hc->bulk_endpoint || !hc->endpoint || !hc->control || !hc->submit || !hc->complete)
        return -1;
    const struct q9_bt_usb_pipe *event = &interface->event;
    const struct q9_bt_usb_pipe *in = &interface->acl_in, *out = &interface->acl_out;
    if (hc->endpoint(hc->ctx, host->handle, event->address, event->packet, event->interval) ||
        hc->bulk_endpoint(hc->ctx, host->handle, in->address, in->packet) ||
        hc->bulk_endpoint(hc->ctx, host->handle, out->address, out->packet)) return -1;
    *io = (struct q9_bt_usb_hci_io){host, command, submit, complete};
    return 0;
}
