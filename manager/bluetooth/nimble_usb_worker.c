#include "nimble_usb_worker.h"
#include "../../driver/bluetooth/usb_port.h"

static void fault(void *context)
{
    struct q9_bt_nimble_usb_worker *worker = context;
    uint32_t lock = worker->lock(worker->context);
    worker->failed = 1;
    worker->unlock(worker->context, lock);
}

static int enqueue(struct q9_bt_nimble_usb_worker *worker, const uint8_t *bytes, size_t length,
                   int command)
{
    if (!length || length > Q9_BT_HCI_ACL_MAX) return -1;
    uint32_t lock = worker->lock(worker->context);
    if (worker->failed || worker->count == Q9_BT_USB_SEND_QUEUE) {
        worker->unlock(worker->context, lock);
        return -1;
    }
    unsigned tail = (worker->head + worker->count) % Q9_BT_USB_SEND_QUEUE;
    struct q9_bt_nimble_usb_packet *packet = &worker->tx[tail];
    for (size_t i = 0; i < length; ++i) packet->bytes[i] = bytes[i];
    packet->length = length;
    packet->command = command;
    ++worker->count;
    worker->unlock(worker->context, lock);
    return 0;
}

static int enqueue_command(void *context, const uint8_t *bytes, size_t length)
{ return enqueue(context, bytes, length, 1); }

static int enqueue_acl(void *context, const uint8_t *bytes, size_t length)
{ return enqueue(context, bytes, length, 0); }

int q9_bt_nimble_usb_start(struct q9_bt_nimble_usb_worker *worker, struct q9a_driver_instance usb,
                           uint32_t (*lock)(void *), void (*unlock)(void *, uint32_t), void *context)
{
    if (!worker || !usb.entry || !lock || !unlock) return -1;
    *worker = (struct q9_bt_nimble_usb_worker){.usb = usb, .lock = lock, .unlock = unlock, .context = context};
    struct q9_bt_usb_hci_sink sink;
    const struct q9_bt_nimble_tx tx = {worker, enqueue_command, enqueue_acl, fault};
    if (q9_bt_nimble_hci_bind(&tx, &sink)) return -1;
    if (q9a_driver_call(&usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_BIND, (uintptr_t)&sink)) {
        q9_bt_nimble_hci_unbind();
        return -1;
    }
    return 0;
}

int q9_bt_nimble_usb_poll(struct q9_bt_nimble_usb_worker *worker)
{
    uint32_t lock = worker->lock(worker->context);
    int failed = worker->failed;
    const struct q9_bt_nimble_usb_packet *packet = worker->count ? &worker->tx[worker->head] : NULL;
    worker->unlock(worker->context, lock);
    if (failed) return -1;
    struct q9_bt_usb_hci *hci = NULL;
    if (q9a_driver_call(&worker->usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_QUERY, (uintptr_t)&hci))
        goto error;
    if (!hci) {
        if (worker->lifetime) goto error;
        return 0;
    }
    if (!hci->lifetime || (worker->lifetime && hci->lifetime != worker->lifetime)) goto error;
    worker->lifetime = hci->lifetime;
    if (q9_bt_usb_hci_poll(hci)) goto error;
    if (packet) {
        int result = packet->command ? q9_bt_usb_hci_command(hci, packet->bytes, packet->length) :
                                       q9_bt_usb_hci_acl(hci, packet->bytes, packet->length);
        if (result < 0) goto error;
        if (!result) {
            lock = worker->lock(worker->context);
            worker->head = (worker->head + 1) % Q9_BT_USB_SEND_QUEUE;
            --worker->count;
            worker->unlock(worker->context, lock);
        }
    }
    lock = worker->lock(worker->context);
    failed = worker->failed;
    worker->unlock(worker->context, lock);
    return failed ? -1 : 1;

error:
    fault(worker);
    return -1;
}

void q9_bt_nimble_usb_stop(struct q9_bt_nimble_usb_worker *worker)
{
    (void)q9a_driver_call(&worker->usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_UNBIND, 0);
    q9_bt_nimble_hci_unbind();
    *worker = (struct q9_bt_nimble_usb_worker){0};
}
