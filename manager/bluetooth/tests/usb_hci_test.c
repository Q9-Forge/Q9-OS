#include "../../../driver/bluetooth/usb_register.h"
#include "../../../driver/bluetooth/usb_proxy.h"
#ifdef Q9_BT_TEST_NATIVE
#include "q9rt.h"
#define assert(test) do { if (!(test)) { q9_putln(1, "FAIL USB HCI: " #test); q9_exit(1); } } while (0)
static int memcmp(const void *a, const void *b, size_t size)
{
    const uint8_t *left = a, *right = b;
    while (size--) {
        if (*left != *right) return *left - *right;
        ++left;
        ++right;
    }
    return 0;
}
#else
#include <assert.h>
#include <stdio.h>
#include <string.h>
#endif

enum { EVENT = 0x81, ACL_IN = 0x82, ACL_OUT = 0x02 };

struct transfer {
    void *buffer;
    unsigned size, actual;
    int done;
};

struct fixture {
    struct transfer event, in, out;
    int endpoints, events, acl, commands;
    int connected, configured, reject, closed, apple_csr;
    uint32_t now;
};

static struct transfer *transfer(struct fixture *f, uint8_t address)
{
    switch (address) {
    case EVENT: return &f->event;
    case ACL_IN: return &f->in;
    case ACL_OUT: return &f->out;
    default: assert(0); return NULL;
    }
}

static int endpoint(void *context, unsigned slot, uint8_t address, uint16_t packet, uint8_t interval)
{
    struct fixture *f = context;
    assert(slot == 1 && address == EVENT && packet == 16 && interval == 1);
    ++f->endpoints;
    return 0;
}

static int bulk(void *context, unsigned slot, uint8_t address, uint16_t packet)
{
    struct fixture *f = context;
    assert(slot == 1 && (address == ACL_IN || address == ACL_OUT) && packet == 64);
    ++f->endpoints;
    return 0;
}

static const uint8_t fixture_desc[] = {
    9, 2, 39, 0, 1, 1, 0, 0x80, 50, 9, 4, 3, 0, 3, 0xe0, 1, 1, 0,
    7, 5, EVENT, 3, 16, 0, 1,
    7, 5, ACL_IN, 2, 64, 0, 0,
    7, 5, ACL_OUT, 2, 64, 0, 0
};
static const uint8_t device_desc[] = {18, 1, 0, 2, 0, 0, 0, 64, 1, 0, 2, 0, 0, 1, 0, 0, 0, 1};

static int control(void *context, unsigned slot, const struct q9_usb_setup *setup,
                   void *data, unsigned *actual)
{
    struct fixture *f = context;
    if (setup->request == 6) {
        const uint8_t *desc = setup->value == 0x100 ? device_desc : fixture_desc;
        assert(setup->length <= (setup->value == 0x100 ? sizeof(device_desc) : sizeof(fixture_desc)));
        memcpy(data, desc, setup->length);
        if (f->apple_csr && setup->value == 0x100 && setup->length >= 12)
            memcpy((uint8_t *)data + 8, "\xac\x05\x06\x82", 4);
        *actual = setup->length;
        return 0;
    }
    if (setup->request == 9) {
        assert(setup->value == 1);
        if (f->reject) return -1;
        ++f->configured;
        *actual = 0;
        return 0;
    }
    assert(slot == 1 && setup->type == (f->apple_csr ? 0x20 : 0x21) &&
           setup->index == (f->apple_csr ? 0 : 3) &&
           setup->request == 0 && setup->value == 0 && setup->length == 3);
    assert(!memcmp(data, "\x03\x0c\x00", 3));
    ++f->commands;
    *actual = setup->length;
    return 0;
}

static int submit(void *context, unsigned slot, uint8_t address, void *data, unsigned size)
{
    assert(slot == 1);
    struct transfer *xfer = transfer(context, address);
    assert(!xfer->buffer);
    *xfer = (struct transfer){.buffer = data, .size = size};
    return 0;
}

static int complete(void *context, unsigned slot, uint8_t address, unsigned *actual)
{
    assert(slot == 1);
    struct transfer *xfer = transfer(context, address);
    assert(xfer->buffer);
    if (!xfer->done) return 0;
    *actual = xfer->actual;
    xfer->buffer = NULL;
    return 1;
}

static void event(void *context, const uint8_t *data, size_t size)
{
    struct fixture *f = context;
    if (data[0] == 0xff) {
        static const uint8_t fragmented[22] = {0xff, 20};
        assert(size == sizeof(fragmented) && !memcmp(data, fragmented, size));
    } else assert(size == 6 && !memcmp(data, "\x0e\x04\x01\x03\x0c\x00", size));
    ++f->events;
}

static void acl(void *context, const uint8_t *data, size_t size)
{
    struct fixture *f = context;
    assert(size == 6 && !memcmp(data, "\x01\x20\x02\x00\x01\xff", size));
    ++f->acl;
}

static void receive(struct transfer *xfer, const char *data, unsigned size)
{
    assert(xfer->buffer && size <= xfer->size);
    memcpy(xfer->buffer, data, size);
    xfer->actual = size;
    xfer->done = 1;
}

static unsigned ports(void *context) { (void)context; return 1; }
static int port_status(void *context, unsigned port, unsigned *speed)
{
    const struct fixture *f = context;
    assert(port == 1);
    *speed = Q9_USB_HIGH;
    return f->connected;
}
static int reset(void *context, unsigned port, unsigned *speed)
{ return port_status(context, port, speed) != 1; }
static int open_slot(void *context, unsigned parent, unsigned port, unsigned speed, unsigned *handle)
{
    (void)context;
    assert(!parent && port == 1 && speed == Q9_USB_HIGH);
    *handle = 1;
    return 0;
}
static int ep0(void *context, unsigned slot, unsigned packet)
{ (void)context; assert(slot == 1 && packet == 64); return 0; }
static int hub(void *context, unsigned slot, unsigned count, unsigned think, unsigned multi)
{ (void)context; (void)slot; (void)count; (void)think; (void)multi; assert(0); return -1; }
static int close_slot(void *context, unsigned slot)
{
    struct fixture *f = context;
    assert(slot == 1);
    ++f->closed;
    f->event = f->in = f->out = (struct transfer){0};
    return 0;
}
static uint32_t millis(void *context) { return ((struct fixture *)context)->now; }
static void delay(void *context, unsigned ticks) { ((struct fixture *)context)->now += ticks; }

static void check_registration(void)
{
    static struct q9_usb_bus bus;
    static struct q9_bt_usb_registration registration;
    struct fixture f = {.connected = 1, .reject = 1};
    const struct q9_usb_controller hc = {
        .ctx = &f, .ports = ports, .port_status = port_status, .port_reset = reset, .open = open_slot,
        .ep0_packet = ep0, .control = control, .hub = hub, .endpoint = endpoint, .bulk_endpoint = bulk,
        .submit = submit, .complete = complete, .close = close_slot, .millis = millis, .delay = delay,
    };
    const struct q9_bt_usb_hci_sink sink = {&f, event, acl};
    assert(!q9_usb_init(&bus, &hc));
    assert(!q9_bt_usb_register(&registration, &bus, &sink));
    q9_usb_poll(&bus);
    assert(!registration.ready && !registration.host.handle && f.closed == 1);
    f.reject = 0;
    f.now += 150;
    q9_usb_poll(&bus);
    assert(registration.ready && registration.host.handle == 1 && f.configured == 1);
    assert(!q9_bt_usb_hci_poll(&registration.transport));
    assert(f.event.buffer && f.in.buffer);
    f.connected = 0;
    f.now += 150;
    q9_usb_poll(&bus);
    assert(!registration.ready && !registration.host.handle && !f.event.buffer && f.closed == 2);
    f.connected = 1;
    f.apple_csr = 1;
    f.now += 150;
    q9_usb_poll(&bus);
    assert(registration.ready && f.configured == 2);
    const uint8_t reset_command[] = {3, 12, 0};
    assert(!q9_bt_usb_hci_command(&registration.transport, reset_command, sizeof(reset_command)));
    assert(f.commands == 1);
    q9_usb_shutdown(&bus);
    assert(!registration.ready && f.closed == 3);
}

static void exercise(void)
{
    uint8_t descriptors[] = {
        9, 2, 39, 0, 1, 1, 0, 0x80, 50, 9, 4, 3, 0, 3, 0xe0, 1, 1, 0,
        7, 5, EVENT, 3, 16, 0, 1,
        7, 5, ACL_IN, 2, 64, 0, 0,
        7, 5, ACL_OUT, 2, 64, 0, 0
    };
    struct q9_bt_usb_interface interface;
    assert(q9_bt_usb_hci_interface(&interface, descriptors, sizeof(descriptors), 0) == 0);
    descriptors[20] = 0;
    assert(q9_bt_usb_hci_interface(&interface, descriptors, sizeof(descriptors), 3) == -1);
    descriptors[20] = EVENT;
    descriptors[27] = EVENT;
    assert(q9_bt_usb_hci_interface(&interface, descriptors, sizeof(descriptors), 3) == -1);
    descriptors[27] = ACL_IN;
    assert(q9_bt_usb_hci_interface(&interface, descriptors, sizeof(descriptors), 3) == 1);

    struct fixture f = {0};
    const struct q9_usb_controller hc = {.ctx = &f, .control = control, .endpoint = endpoint,
        .bulk_endpoint = bulk, .submit = submit, .complete = complete};
    struct q9_bt_usb_host host = {&hc, 1, 1};
    struct q9_bt_usb_hci_io io;
    assert(!q9_bt_usb_host_bind(&host, &interface, &io) && f.endpoints == 3);
    const struct q9_bt_usb_hci_sink sink = {&f, event, acl};
    struct q9_bt_usb_hci hci;
    assert(!q9_bt_usb_hci_init(&hci, &interface, &io, &sink));
    assert(!q9_bt_usb_hci_poll(&hci));
    const uint8_t reset[] = {3, 12, 0}, packet[] = {1, 32, 2, 0, 1, 255};
    assert(q9_bt_usb_hci_command(&hci, reset, 2) == -1);
    assert(!q9_bt_usb_hci_command(&hci, reset, sizeof(reset)) && f.commands == 1);
    assert(!q9_bt_usb_hci_acl(&hci, packet, sizeof(packet)));
    assert(!memcmp(f.out.buffer, packet, sizeof(packet)));
    assert(q9_bt_usb_hci_acl(&hci, packet, sizeof(packet)) == 1);
    f.out.actual = sizeof(packet);
    f.out.done = 1;
    receive(&f.event, "\x0e\x04\x01\x03\x0c\x00", 6);
    receive(&f.in, (const char *)packet, sizeof(packet));
    assert(!q9_bt_usb_hci_poll(&hci) && f.events == 1 && f.acl == 1 && !hci.out_length);
    assert(f.event.size == 16);
    const char fragmented[22] = {(char)0xff, 20};
    receive(&f.event, fragmented, 16);
    assert(!q9_bt_usb_hci_poll(&hci) && f.events == 1);
    receive(&f.event, fragmented + 16, 6);
    assert(!q9_bt_usb_hci_poll(&hci) && f.events == 2);
    receive(&f.event, "\x0e\x05\x01\x03\x0c\x00", 6);
    assert(q9_bt_usb_hci_poll(&hci) == -1 && f.events == 2);
    assert(q9_bt_usb_hci_acl(&hci, packet, sizeof(packet)) == -1);
}

static int proxy_control(void *context, unsigned handle, const struct q9_usb_setup *setup,
                         void *data, unsigned *actual)
{
    unsigned *attempts = context;
    assert(handle == 7 && setup->type == 0x40 && !setup->request && !setup->value &&
           !setup->index && !setup->length && !data && *actual == 0);
    ++*attempts;
    return -1; /* The device dropped off the bus before acknowledging. */
}

static void check_proxy_request(void)
{
    unsigned attempts = 0;
    const struct q9_usb_controller hc = {.ctx = &attempts, .control = proxy_control};
    struct q9_usb_device device = {.active = 1, .handle = 7, .vendor = 0x05ac, .product = 0x8206};
    assert(!q9_bt_usb_request_hci(&hc, &device) && !attempts);
    device.product = 0x1000;
    assert(q9_bt_usb_request_hci(&hc, &device) == 1 && attempts == 1);
    device.active = 0;
    assert(!q9_bt_usb_request_hci(&hc, &device) && attempts == 1);
}

#ifdef Q9_BT_TEST_NATIVE
int q9a_program(const char *args)
{
    (void)args;
    exercise();
    check_registration();
    check_proxy_request();
    q9_putln(1, "PASS USB HCI register, rollback, reattach, command, event and ACL");
    q9_putln(1, "PASS Apple HID proxy mode request");
    return 0;
}
#else
int main(void)
{
    exercise();
    check_registration();
    check_proxy_request();
    puts("PASS USB HCI register, rollback, reattach, command, event and ACL");
    puts("PASS Apple HID proxy mode request");
}
#endif
