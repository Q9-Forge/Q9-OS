#include "nimble_hci.h"
#include "host/ble_hs.h"
#include "nimble/transport.h"
#include "os/os_mbuf.h"
#include <string.h>

static struct q9_bt_nimble_tx controller;

static void receive_event(void *context, const uint8_t *data, size_t size)
{
    const struct q9_bt_nimble_tx *tx = context;
    if (size < 2 || size > MYNEWT_VAL(BLE_TRANSPORT_EVT_SIZE) || data[1] != size - 2 ||
        (data[0] == BLE_HCI_EVCODE_COMMAND_COMPLETE && size < 5) ||
        (data[0] == BLE_HCI_EVCODE_COMMAND_STATUS && size < 6)) {
        tx->fault(tx->context);
        return;
    }
    void *event = ble_transport_alloc_evt(0);
    if (!event) {
        tx->fault(tx->context);
        return;
    }
    memset(event, 0, MYNEWT_VAL(BLE_TRANSPORT_EVT_SIZE));
    memcpy(event, data, size);
    if (ble_transport_to_hs_evt(event)) tx->fault(tx->context);
}

static void receive_acl(void *context, const uint8_t *data, size_t size)
{
    const struct q9_bt_nimble_tx *tx = context;
    struct os_mbuf *packet = ble_transport_alloc_acl_from_ll();
    if (!packet) {
        tx->fault(tx->context);
        return;
    }
    if (size > Q9_BT_HCI_ACL_MAX || os_mbuf_append(packet, data, (uint16_t)size)) {
        os_mbuf_free_chain(packet);
        tx->fault(tx->context);
        return;
    }
    if (ble_transport_to_hs_acl(packet)) tx->fault(tx->context);
}

int q9_bt_nimble_hci_bind(const struct q9_bt_nimble_tx *tx, struct q9_bt_usb_hci_sink *sink)
{
    if (!tx || !tx->command || !tx->acl || !tx->fault || !sink || controller.command)
        return -1;
    controller = *tx;
    *sink = (struct q9_bt_usb_hci_sink){&controller, receive_event, receive_acl};
    return 0;
}

void q9_bt_nimble_hci_unbind(void)
{
    controller = (struct q9_bt_nimble_tx){0};
}

void ble_transport_ll_init(void)
{
    /* The Q9 device worker owns USB initialization and removal. */
}

int ble_transport_to_ll_cmd_impl(void *buffer)
{
    const uint8_t *command = buffer;
    int status = controller.command ? controller.command(controller.context, command, 3U + command[2]) : -1;
    ble_transport_free(buffer);
    return status ? BLE_HS_ECONTROLLER : 0;
}

int ble_transport_to_ll_acl_impl(struct os_mbuf *mbuf)
{
    uint8_t data[Q9_BT_HCI_ACL_MAX];
    int size = OS_MBUF_PKTLEN(mbuf);
    int status = BLE_HS_ECONTROLLER;
    if (controller.acl && size >= 4 && size <= (int)sizeof(data) &&
        !os_mbuf_copydata(mbuf, 0, size, data) && !controller.acl(controller.context, data, (size_t)size))
        status = 0;
    os_mbuf_free_chain(mbuf);
    return status;
}

int ble_transport_to_ll_iso_impl(struct os_mbuf *mbuf)
{
    os_mbuf_free_chain(mbuf);
    return BLE_HS_ENOTSUP;
}
