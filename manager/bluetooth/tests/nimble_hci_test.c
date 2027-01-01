#include "../nimble_usb_worker.h"
#include "../../../driver/bluetooth/usb_port.h"
#include "host/ble_hs.h"
#include "nimble/transport.h"
#include "os/os_mbuf.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct fixture {
    unsigned event, rx, command, tx, fault, free_command, free_acl;
};

static struct fixture f;
static const uint8_t command[] = {3, 12, 0};
static const uint8_t event[] = {14, 4, 1, 3, 12, 0};
static const uint8_t acl[] = {1, 32, 2, 0, 1, 255};

void *ble_transport_alloc_evt(int discardable)
{
    assert(!discardable);
    return malloc(MYNEWT_VAL(BLE_TRANSPORT_EVT_SIZE));
}

struct os_mbuf *ble_transport_alloc_acl_from_ll(void)
{
    struct os_mbuf *mbuf = calloc(1, sizeof(*mbuf) + sizeof(struct os_mbuf_pkthdr) + sizeof(acl));
    assert(mbuf);
    mbuf->om_pkthdr_len = sizeof(struct os_mbuf_pkthdr);
    mbuf->om_data = (uint8_t *)mbuf + sizeof(*mbuf) + sizeof(struct os_mbuf_pkthdr);
    return mbuf;
}

int os_mbuf_copydata(const struct os_mbuf *mbuf, int offset, int length, void *out)
{
    assert(!offset && length == sizeof(acl));
    memcpy(out, mbuf->om_data, (size_t)length);
    return 0;
}

int os_mbuf_append(struct os_mbuf *mbuf, const void *data, uint16_t length)
{
    assert(length == sizeof(acl));
    memcpy(mbuf->om_data, data, length);
    OS_MBUF_PKTLEN(mbuf) = length;
    return 0;
}

int os_mbuf_free_chain(struct os_mbuf *mbuf)
{
    ++f.free_acl;
    free(mbuf);
    return 0;
}

void ble_transport_free(void *data)
{
    ++f.free_command;
    free(data);
}

int ble_transport_to_hs_evt_impl(void *data)
{
    assert(!memcmp(data, event, sizeof(event)));
    ++f.event;
    free(data);
    return 0;
}

int ble_transport_to_hs_acl_impl(struct os_mbuf *mbuf)
{
    assert(OS_MBUF_PKTLEN(mbuf) == sizeof(acl) && !memcmp(mbuf->om_data, acl, sizeof(acl)));
    ++f.rx;
    return os_mbuf_free_chain(mbuf);
}

static int send_command(void *context, const uint8_t *data, size_t length)
{
    struct fixture *fixture = context;
    assert(length == sizeof(command) && !memcmp(data, command, length));
    ++fixture->command;
    return 0;
}

static int send_acl(void *context, const uint8_t *data, size_t length)
{
    struct fixture *fixture = context;
    assert(length == sizeof(acl) && !memcmp(data, acl, length));
    ++fixture->tx;
    return 0;
}

static void fault(void *context)
{
    struct fixture *fixture = context;
    ++fixture->fault;
}

static struct q9_bt_usb_port port;
static struct q9_bt_usb_hci controller;

static int64_t usb_control(void *context, uint64_t op, uintptr_t a, uintptr_t b)
{
    assert(op == Q9D_BT_USB_TRANSPORT);
    return q9_bt_usb_port_control(context, &controller, a, b);
}

static int send_usb_command(void *context, uint8_t interface, const void *data, size_t length)
{
    assert(interface == 0);
    return send_command(context, data, length);
}

static int submit_usb(void *context, uint8_t address, void *data, size_t size)
{
    if (address == 2) return send_acl(context, data, size);
    assert(address == 0x81 || address == 0x82);
    return 0;
}

static int complete_usb(void *context, uint8_t address, size_t *size)
{
    (void)context;
    if (address != 2) return 0;
    *size = sizeof(acl);
    return 1;
}

static uint32_t lock(void *context) { (void)context; return 0; }
static void unlock(void *context, uint32_t state) { (void)context; (void)state; }

static void queue_command(void)
{
    void *data = malloc(sizeof(command));
    assert(data);
    memcpy(data, command, sizeof(command));
    assert(!ble_transport_to_ll_cmd_impl(data));
}

static void test_usb_worker(void)
{
    struct q9_bt_nimble_usb_worker worker;
    const struct q9a_driver_instance binding = {&port, usb_control};
    const struct q9_bt_usb_interface interface = {
        .event = {.address = 0x81}, .acl_in = {.address = 0x82}, .acl_out = {.address = 2}
    };
    const struct q9_bt_usb_hci_io io = {&f, send_usb_command, submit_usb, complete_usb};
    const struct q9_bt_usb_hci_sink sink = {&port, q9_bt_usb_port_event, q9_bt_usb_port_acl};
    assert(!q9_bt_usb_hci_init(&controller, &interface, &io, &sink));
    controller.lifetime = 1;
    assert(!q9_bt_nimble_usb_start(&worker, binding, lock, unlock, NULL));

    for (unsigned i = 0; i < Q9_BT_USB_SEND_QUEUE; ++i) queue_command();
    void *data = malloc(sizeof(command));
    assert(data);
    memcpy(data, command, sizeof(command));
    assert(ble_transport_to_ll_cmd_impl(data));
    assert(f.command == 1);
    for (unsigned i = 0; i < Q9_BT_USB_SEND_QUEUE; ++i)
        assert(q9_bt_nimble_usb_poll(&worker) == 1);
    assert(f.command == 1 + Q9_BT_USB_SEND_QUEUE);

    struct os_mbuf *mbuf = ble_transport_alloc_acl_from_ll();
    assert(!os_mbuf_append(mbuf, acl, sizeof(acl)));
    assert(!ble_transport_to_ll_acl_impl(mbuf));
    assert(q9_bt_nimble_usb_poll(&worker) == 1 && f.tx == 2);
    ++controller.lifetime;
    queue_command();
    assert(q9_bt_nimble_usb_poll(&worker) == -1 && f.command == 1 + Q9_BT_USB_SEND_QUEUE);
    q9_bt_nimble_usb_stop(&worker);
    assert(!port.client.event);
    puts("PASS private USB worker command queue, ACL transfer and controller replacement");
}

int main(void)
{
    struct q9_bt_usb_hci_sink sink;
    const struct q9_bt_nimble_tx tx = {&f, send_command, send_acl, fault};
    assert(!q9_bt_nimble_hci_bind(&tx, &sink));
    assert(q9_bt_nimble_hci_bind(&tx, &sink));
    sink.event(sink.context, event, sizeof(event));
    const uint8_t truncated_ack[] = {14, 1, 1};
    sink.event(sink.context, truncated_ack, sizeof(truncated_ack));
    sink.acl(sink.context, acl, sizeof(acl));
    void *data = malloc(sizeof(command));
    assert(data);
    memcpy(data, command, sizeof(command));
    assert(!ble_transport_to_ll_cmd_impl(data));
    struct os_mbuf *mbuf = ble_transport_alloc_acl_from_ll();
    assert(!os_mbuf_append(mbuf, acl, sizeof(acl)));
    assert(!ble_transport_to_ll_acl_impl(mbuf));
    assert(f.event == 1 && f.rx == 1 && f.command == 1 && f.tx == 1 && f.fault == 1 &&
           f.free_command == 1 && f.free_acl == 2);
    q9_bt_nimble_hci_unbind();
    data = malloc(sizeof(command));
    assert(data);
    memcpy(data, command, sizeof(command));
    assert(ble_transport_to_ll_cmd_impl(data) && f.free_command == 2);
    puts("PASS NimBLE HCI forwarding, malformed reply rejection and packet ownership");
    test_usb_worker();
}
