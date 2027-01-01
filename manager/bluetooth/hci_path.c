#include "hci_path.h"
#include "q9errno.h"
#include "../../driver/bluetooth/usb_port.h"

static void enqueue(struct q9_bt_hci_path *path, uint8_t format, const uint8_t *data, size_t size)
{
    if (path->count == Q9_BT_PATH_QUEUE || size >= Q9_BT_FRAME_SIZE) {
        path->failed = 1;
        return;
    }
    unsigned slot = (path->head + path->count) % Q9_BT_PATH_QUEUE;
    path->queue[slot].bytes[0] = format;
    for (size_t i = 0; i < size; ++i) path->queue[slot].bytes[i + 1] = data[i];
    path->queue[slot].size = size + 1;
    ++path->count;
}

static void receive_event(void *context, const uint8_t *data, size_t size)
{
    struct q9_bt_hci_path *path = context;
    if (size >= 5 && data[0] == 0x0e) path->command_credits = data[2];
    if (size == 6 && data[0] == 0x0f) path->command_credits = data[3];
    enqueue(path, Q9_BT_FRAME_EVENT, data, size);
}

static void receive_acl(void *context, const uint8_t *data, size_t size)
{ enqueue(context, Q9_BT_FRAME_ACL, data, size); }

int q9_bt_hci_path_start(struct q9_bt_hci_path *path, const struct q9a_driver_instance *usb)
{
    *path = (struct q9_bt_hci_path){.usb = *usb};
    volatile struct q9_bt_usb_hci_sink binding;
    binding.context = path;
    binding.event = receive_event;
    binding.acl = receive_acl;
    const struct q9_bt_usb_hci_sink sink = binding;
    if (q9a_driver_call(usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_BIND, (uintptr_t)&sink))
        return -Q9_ERR_NOTRDY;
    path->active = 1;
    return 0;
}

static struct q9_bt_usb_hci *controller(struct q9_bt_hci_path *path)
{
    struct q9_bt_usb_hci *hci = NULL;
    if (q9a_driver_call(&path->usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_QUERY, (uintptr_t)&hci) ||
        (path->lifetime && (!hci || hci->lifetime != path->lifetime)) ||
        (hci && !hci->lifetime)) {
        path->failed = 1;
        return NULL;
    }
    if (hci) path->lifetime = hci->lifetime;
    return hci;
}

int q9_bt_hci_path_read(struct q9_bt_hci_path *path, uint8_t *out, size_t capacity)
{
    if (!out || capacity < Q9_BT_FRAME_SIZE) return -Q9_ERR_PARAM;
    if (!path->active || path->failed) return -Q9_ERR_NOTRDY;
    (void)q9a_driver_call(&path->usb, Q9D_POLL, 0, 0);
    struct q9_bt_usb_hci *hci = controller(path);
    if (path->failed) return -Q9_ERR_NOTRDY;
    if (!hci) {
        if (!path->activated &&
            q9a_driver_call(&path->usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_ACTIVATE_PROXY, 0) > 0)
            path->activated = 1;
        out[0] = 0;
        return 1;
    }
    if (!path->ready_sent) {
        path->command_credits = 1;
        if (q9_bt_usb_hci_poll(hci)) {
            path->failed = 1;
            return -Q9_ERR_NOTRDY;
        }
        path->ready_sent = 1;
        out[0] = Q9_BT_FRAME_READY;
        return 1;
    }
    if (path->count <= Q9_BT_PATH_QUEUE - 2 && q9_bt_usb_hci_poll(hci))
        path->failed = 1;
    if (path->failed) return -Q9_ERR_NOTRDY;
    if (!path->count) {
        out[0] = 0;
        return 1;
    }
    unsigned slot = path->head;
    size_t length = path->queue[slot].size;
    volatile uint8_t *bytes = path->queue[slot].bytes;
    for (size_t i = 0; i < length; ++i) {
        out[i] = bytes[i];
        bytes[i] = 0;
    }
    path->head = (slot + 1) % Q9_BT_PATH_QUEUE;
    --path->count;
    return (int)length;
}

int q9_bt_hci_path_write(struct q9_bt_hci_path *path, const uint8_t *data, size_t size)
{
    if (!data || !size || size > Q9_BT_FRAME_SIZE) return -Q9_ERR_PARAM;
    if (!path->active || path->failed) return -Q9_ERR_NOTRDY;
    int result;
    struct q9_bt_usb_hci *hci = controller(path);
    if (!hci) return -Q9_ERR_NOTRDY;
    switch (data[0]) {
    case Q9_BT_FRAME_COMMAND:
        if (!path->command_credits) return -Q9_ERR_EAGAIN;
        result = q9_bt_usb_hci_command(hci, data + 1, size - 1);
        if (!result) --path->command_credits;
        break;
    case Q9_BT_FRAME_ACL:
        result = q9_bt_usb_hci_acl(hci, data + 1, size - 1);
        if (result == 1) return -Q9_ERR_EAGAIN;
        break;
    case Q9_BT_FRAME_KEYBOARD:
        if (size != 9) return -Q9_ERR_PARAM;
        result = (int)q9a_driver_call(&path->usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_KEYBOARD,
                                     (uintptr_t)(data + 1));
        break;
    case Q9_BT_FRAME_RELEASE_KEYS:
        if (size != 1) return -Q9_ERR_PARAM;
        result = (int)q9a_driver_call(&path->usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_RELEASE_KEYS, 0);
        break;
    case Q9_BT_FRAME_MOUSE:
        if (size != 5) return -Q9_ERR_PARAM;
        result = (int)q9a_driver_call(&path->usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_MOUSE,
                                     (uintptr_t)(data + 1));
        break;
    case Q9_BT_FRAME_RELEASE_MOUSE:
        if (size != 1) return -Q9_ERR_PARAM;
        result = (int)q9a_driver_call(&path->usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_RELEASE_MOUSE, 0);
        break;
    default: return -Q9_ERR_PARAM;
    }
    return result ? -Q9_ERR_NOTRDY : (int)size;
}

void q9_bt_hci_path_stop(struct q9_bt_hci_path *path)
{
    if (path->active)
        (void)q9a_driver_call(&path->usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_UNBIND, 0);
    volatile uint8_t *bytes = (void *)path;
    for (size_t i = 0; i < sizeof(*path); ++i) bytes[i] = 0;
}
