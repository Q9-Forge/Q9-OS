#include "bluetooth.h"
#include "../../bluetooth/usb_port.h"
#include "tusb.h"
#include "host/usbh_pvt.h"

enum { USB_BUFFER_SIZE = 2048 };
struct pipe {
    uint8_t dma[USB_BUFFER_SIZE] __attribute__((aligned(4)));
    struct q9_bt_usb_pipe descriptor;
    uint8_t *bytes;
    size_t capacity, actual;
    int pending, done;
};

static struct {
    struct q9_bt_usb_hci hci;
    struct q9_bt_usb_port port;
    struct pipe endpoints[3];
    tusb_control_request_t setup;
    uint8_t command[258] __attribute__((aligned(4)));
    uint8_t device, ready, device_recipient;
    int control_pending;
    uint32_t lifetime;
} bluetooth;

static struct pipe *find_pipe(uint8_t address)
{
    for (unsigned i = 0; i < 3; ++i)
        if (bluetooth.endpoints[i].descriptor.address == address) return &bluetooth.endpoints[i];
    return NULL;
}

static void command_complete(tuh_xfer_t *transfer)
{
    if (transfer->daddr != bluetooth.device) return;
    bluetooth.control_pending = 0;
    if (transfer->result != XFER_RESULT_SUCCESS || transfer->actual_len != bluetooth.setup.wLength)
        bluetooth.hci.failed = 1;
}

static int command(void *context, uint8_t interface, const void *data, size_t length)
{
    (void)context;
    if (!bluetooth.ready || bluetooth.control_pending || length > sizeof(bluetooth.command))
        return -1;
    const uint8_t *bytes = data;
    for (size_t i = 0; i < length; ++i) bluetooth.command[i] = bytes[i];
    bluetooth.setup = (tusb_control_request_t){
        .bmRequestType = bluetooth.device_recipient ? 0x20 : 0x21,
        .wIndex = bluetooth.device_recipient ? 0 : interface, .wLength = (uint16_t)length
    };
    tuh_xfer_t transfer = {.daddr = bluetooth.device, .setup = &bluetooth.setup,
        .buffer = bluetooth.command, .complete_cb = command_complete};
    bluetooth.control_pending = 1;
    if (tuh_control_xfer(&transfer)) return 0;
    bluetooth.control_pending = 0;
    return -1;
}

static int submit(void *context, uint8_t address, void *data, size_t length)
{
    (void)context;
    struct pipe *pipe = find_pipe(address);
    if (!bluetooth.ready || !pipe || pipe->pending || !length || length > sizeof(pipe->dma))
        return -1;
    size_t transfer = length;
    if (address & 0x80) {
        const unsigned packet = pipe->descriptor.packet;
        transfer = (length + packet - 1) / packet * packet;
        if (transfer > sizeof(pipe->dma)) return -1;
    } else {
        const uint8_t *bytes = data;
        for (size_t i = 0; i < length; ++i) pipe->dma[i] = bytes[i];
    }
    if (!usbh_edpt_claim(bluetooth.device, address)) return -1;
    pipe->bytes = data;
    pipe->capacity = length;
    pipe->pending = 1;
    pipe->done = 0;
    if (usbh_edpt_xfer(bluetooth.device, address, pipe->dma, (uint16_t)transfer)) return 0;
    pipe->pending = 0;
    return -1;
}

static int complete(void *context, uint8_t address, size_t *size)
{
    (void)context;
    struct pipe *pipe = find_pipe(address);
    if (!pipe || !pipe->pending) return -1;
    int status = pipe->done;
    if (!status) return 0;
    pipe->pending = 0;
    if (status < 0) return -1;
    *size = pipe->actual;
    if (address & 0x80)
        for (size_t i = 0; i < *size; ++i) pipe->bytes[i] = pipe->dma[i];
    return 1;
}

static bool transferred(uint8_t device, uint8_t address, xfer_result_t status, uint32_t length)
{
    if (device != bluetooth.device) return false;
    struct pipe *pipe = find_pipe(address);
    if (!pipe || !pipe->pending) return false;
    pipe->actual = length;
    pipe->done = status == XFER_RESULT_SUCCESS && length <= pipe->capacity ? 1 : -1;
    return true;
}

static uint16_t open_interface(uint8_t port, uint8_t device, const tusb_desc_interface_t *descriptor,
                               uint16_t size)
{
    (void)port;
    if (bluetooth.device) return 0;
    const uint8_t *desc = (const uint8_t *)descriptor;
    struct q9_bt_usb_interface interface;
    int used = q9_bt_usb_hci_endpoints(&interface, desc, size);
    if (used <= 0) return 0;
    for (unsigned offset = desc[0]; offset < (unsigned)used; offset += desc[offset]) {
        const uint8_t *endpoint = desc + offset;
        if (endpoint[1] == 5 && (endpoint[2] == interface.event.address ||
            endpoint[2] == interface.acl_in.address || endpoint[2] == interface.acl_out.address) &&
            !tuh_edpt_open(device, (const tusb_desc_endpoint_t *)endpoint)) return 0;
    }
    const struct q9_bt_usb_hci_io io = {NULL, command, submit, complete};
    const struct q9_bt_usb_hci_sink sink = {&bluetooth.port, q9_bt_usb_port_event, q9_bt_usb_port_acl};
    if (q9_bt_usb_hci_init(&bluetooth.hci, &interface, &io, &sink)) return 0;
    bluetooth.endpoints[0].descriptor = interface.event;
    bluetooth.endpoints[1].descriptor = interface.acl_in;
    bluetooth.endpoints[2].descriptor = interface.acl_out;
    tusb_desc_device_t device_descriptor;
    bluetooth.device_recipient = tuh_descriptor_get_device_local(device, &device_descriptor) &&
        device_descriptor.bDeviceClass == 0xe0 && device_descriptor.bDeviceSubClass == 1 &&
        device_descriptor.bDeviceProtocol == 1;
    bluetooth.device = device;
    return (uint16_t)used;
}

static bool set_config(uint8_t device, uint8_t interface)
{
    if (device == bluetooth.device && interface == bluetooth.hci.interface.number &&
        bluetooth.lifetime != UINT32_MAX) {
        bluetooth.hci.lifetime = ++bluetooth.lifetime;
        bluetooth.ready = 1;
    }
    usbh_driver_set_config_complete(device, interface);
    return true;
}

static void close_device(uint8_t device)
{
    if (device != bluetooth.device) return;
    bluetooth.ready = 0;
    bluetooth.device = 0;
    bluetooth.control_pending = 0;
    for (unsigned i = 0; i < 3; ++i) bluetooth.endpoints[i].pending = 0;
}

static bool init(void) { return true; }

const usbh_class_driver_t *usbh_app_driver_get_cb(uint8_t *count)
{
    static const usbh_class_driver_t driver = {
        .name = "Bluetooth HCI", .init = init, .open = open_interface,
        .set_config = set_config, .xfer_cb = transferred, .close = close_device
    };
    *count = 1;
    return &driver;
}

void q9_pi_bt_usb_stopped(void)
{
    if (bluetooth.device) close_device(bluetooth.device);
    q9_bt_usb_port_control(&bluetooth.port, NULL, Q9_BT_USB_UNBIND, 0);
}

int q9_pi_bt_usb_control(uintptr_t operation, uintptr_t argument)
{
    return q9_bt_usb_port_control(&bluetooth.port, bluetooth.ready ? &bluetooth.hci : NULL,
                                 operation, argument);
}
