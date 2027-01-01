#include "usb_hci.h"

static uint16_t le16(const uint8_t *bytes)
{
    return (uint16_t)(bytes[0] | (uint16_t)bytes[1] << 8);
}

static int endpoint_valid(uint8_t address)
{
    return (address & 15) && !(address & 0x70);
}

int q9_bt_usb_hci_endpoints(struct q9_bt_usb_interface *out, const uint8_t *desc, size_t length)
{
    if (!out || !desc || length < 9 || desc[0] < 9 || desc[0] > length || desc[1] != 4)
        return -1;
    if (desc[3] || desc[5] != 0xe0 || desc[6] != 1 || desc[7] != 1) return 0;
    struct q9_bt_usb_interface result = {.number = desc[2]};
    size_t offset = desc[0];
    for (; offset < length; offset += desc[offset]) {
        const uint8_t *d = desc + offset;
        if (length - offset < 2 || d[0] < 2 || d[0] > length - offset) return -1;
        if (d[1] == 4 || d[1] == 11) break;
        if (d[1] != 5) continue;
        if (d[0] < 7 || !endpoint_valid(d[2])) return -1;
        unsigned type = d[3] & 3;
        struct q9_bt_usb_pipe *pipe;
        if (type == 3 && d[2] & 0x80) pipe = &result.event;
        else if (type == 2) pipe = d[2] & 0x80 ? &result.acl_in : &result.acl_out;
        else continue;
        uint16_t packet = le16(d + 4);
        if (pipe->address || !packet || packet > 1024 || (type == 3 && !d[6])) return -1;
        *pipe = (struct q9_bt_usb_pipe){packet, d[2], d[6]};
    }
    if (!result.event.address || !result.acl_in.address || !result.acl_out.address ||
        result.event.address == result.acl_in.address) return -1;
    *out = result;
    return (int)offset;
}

int q9_bt_usb_hci_interface(struct q9_bt_usb_interface *out, const uint8_t *desc,
                            size_t length, uint8_t number)
{
    if (!out || !desc || length < 9 || desc[0] != 9 || desc[1] != 2 ||
        le16(desc + 2) != length) return -1;
    struct q9_bt_usb_interface selected;
    int found = 0;
    for (size_t offset = 9; offset < length; offset += desc[offset]) {
        const uint8_t *d = desc + offset;
        if (length - offset < 2 || d[0] < 2 || d[0] > length - offset) return -1;
        if (d[1] != 4) continue;
        if (d[0] < 9) return -1;
        if (d[2] != number) continue;
        struct q9_bt_usb_interface candidate;
        int status = q9_bt_usb_hci_endpoints(&candidate, d, length - offset);
        if (status < 0 || (status && found)) return -1;
        if (status) {
            found = 1;
            selected = candidate;
        }
    }
    if (found) *out = selected;
    return found;
}

int q9_bt_usb_hci_init(struct q9_bt_usb_hci *hci, const struct q9_bt_usb_interface *interface,
                       const struct q9_bt_usb_hci_io *io, const struct q9_bt_usb_hci_sink *sink)
{
    if (!hci || !interface || !io || !sink || !io->command || !io->submit || !io->complete ||
        !sink->event || !sink->acl ||
        !endpoint_valid(interface->event.address) || !(interface->event.address & 0x80) ||
        interface->event.packet < 2 || interface->event.packet > Q9_BT_HCI_EVENT_MAX ||
        !endpoint_valid(interface->acl_in.address) || !(interface->acl_in.address & 0x80) ||
        !endpoint_valid(interface->acl_out.address) || (interface->acl_out.address & 0x80) ||
        interface->event.address == interface->acl_in.address) return -1;
    *hci = (struct q9_bt_usb_hci){.io = *io, .sink = *sink, .interface = *interface};
    return 0;
}

static int receive_event(struct q9_bt_usb_hci *hci)
{
    const struct q9_bt_usb_pipe *pipe = &hci->interface.event;
    size_t capacity = sizeof(hci->event) - hci->event_length;
    if (capacity > pipe->packet) capacity = pipe->packet;
    if (hci->event_pending) {
        size_t size = 0;
        int status = hci->io.complete(hci->io.context, pipe->address, &size);
        if (!status) return 0;
        hci->event_pending = 0;
        if (status != 1 || !size || size > capacity) return -1;
        hci->event_length += size;
        if (hci->event_length < 2) return -1;
        size_t expected = (size_t)hci->event[1] + 2;
        if (hci->event_length > expected) return -1;
        if (hci->event_length == expected) {
            hci->sink.event(hci->sink.context, hci->event, expected);
            hci->event_length = 0;
        } else if (size != capacity) return -1;
        capacity = sizeof(hci->event) - hci->event_length;
        if (capacity > pipe->packet) capacity = pipe->packet;
    }
    if (hci->io.submit(hci->io.context, pipe->address, hci->event + hci->event_length, capacity))
        return -1;
    hci->event_pending = 1;
    return 0;
}

static int receive_acl(struct q9_bt_usb_hci *hci)
{
    uint8_t endpoint = hci->interface.acl_in.address;
    if (hci->in_pending) {
        size_t size = 0;
        int status = hci->io.complete(hci->io.context, endpoint, &size);
        if (!status) return 0;
        hci->in_pending = 0;
        if (status != 1 || size < 4 || size > sizeof(hci->in) ||
            le16(hci->in + 2) != size - 4) return -1;
        hci->sink.acl(hci->sink.context, hci->in, size);
    }
    if (hci->io.submit(hci->io.context, endpoint, hci->in, sizeof(hci->in))) return -1;
    hci->in_pending = 1;
    return 0;
}

int q9_bt_usb_hci_poll(struct q9_bt_usb_hci *hci)
{
    if (hci->failed) return -1;
    if (hci->out_length) {
        size_t actual = 0;
        int status = hci->io.complete(hci->io.context, hci->interface.acl_out.address, &actual);
        if (status && (status != 1 || actual != hci->out_length)) goto failed;
        if (status) hci->out_length = 0;
    }
    if (receive_event(hci) || receive_acl(hci)) goto failed;
    return 0;

failed:
    hci->failed = 1;
    return -1;
}

int q9_bt_usb_hci_command(struct q9_bt_usb_hci *hci, const uint8_t *data, size_t size)
{
    if (hci->failed || !data || size < 3 || data[2] != size - 3) return -1;
    return hci->io.command(hci->io.context, hci->interface.number, data, size);
}

int q9_bt_usb_hci_acl(struct q9_bt_usb_hci *hci, const uint8_t *data, size_t size)
{
    if (hci->failed || !data || size < 4 || size > sizeof(hci->out) ||
        le16(data + 2) != size - 4) return -1;
    if (hci->out_length) return 1;
    for (size_t i = 0; i < size; ++i) hci->out[i] = data[i];
    if (hci->io.submit(hci->io.context, hci->interface.acl_out.address, hci->out, size)) return -1;
    hci->out_length = size;
    return 0;
}
