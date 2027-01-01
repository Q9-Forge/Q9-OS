/* QEMU-only USB controller and key provider. The HCI, host worker, and
 * Bluetooth file manager are the same implementations used by the runtime. */
#include "../classic_runtime.h"
#include "../../../driver/bluetooth/usb_port.h"
#include "bond_fixture.h"
#include "q9errno.h"

struct simulated_radio {
    struct q9_bt_usb_hci controller;
    struct q9_bt_usb_port port;
    uint8_t *event;
    unsigned reset, ready_polls, ticks;
};

static struct simulated_radio radio;
static struct q9_bt_classic_runtime runtime;
static struct q9_hid_input input;

static int open_key(void *context, struct q9_bt_bond_crypto *crypto)
{
    (void)context;
    *crypto = (struct q9_bt_bond_crypto){NULL, fixture_seal, fixture_unseal};
    return 0;
}

static void close_key(void *context) { (void)context; }

static int read_slot(void *context, unsigned slot, uint8_t *buffer, size_t capacity)
{
    (void)context; (void)slot; (void)buffer; (void)capacity;
    return 0;
}

static int write_slot(void *context, unsigned slot, const uint8_t *buffer, size_t length)
{
    (void)context; (void)slot; (void)buffer; (void)length;
    return -1;
}

static int remove_slot(void *context, unsigned slot)
{
    (void)context; (void)slot;
    return -1;
}

static uint32_t lock(void *context) { (void)context; return 0; }
static void unlock(void *context, uint32_t state) { (void)context; (void)state; }
static uint32_t millis(void *context) { return ((const struct simulated_radio *)context)->ticks; }
static int pin(void *context, uint32_t *value) { (void)context; *value = 123456; return 0; }

static int command(void *context, uint8_t interface, const void *data, size_t size)
{
    struct simulated_radio *radio = context;
    const uint8_t *bytes = data;
    if (interface || size != 3 || bytes[0] != 3 || bytes[1] != 12 || bytes[2]) return -1;
    radio->reset = 1;
    return 0;
}

static int submit(void *context, uint8_t endpoint, void *buffer, size_t size)
{
    struct simulated_radio *radio = context;
    if (endpoint == 0x81) {
        if (size < 6 || radio->event) return -1;
        radio->event = buffer;
    }
    return endpoint == 0x81 || endpoint == 0x82 ? 0 : -1;
}

static int complete(void *context, uint8_t endpoint, size_t *size)
{
    struct simulated_radio *radio = context;
    if (endpoint == 0x82) return 0;
    if (endpoint != 0x81 || !radio->event) return -1;
    if (radio->reset == 2 && ++radio->ready_polls > 6) return -1;
    if (radio->reset != 1) return 0;
    const uint8_t event[] = {0x0e, 4, 1, 3, 12, 0};
    for (unsigned i = 0; i < sizeof(event); ++i) radio->event[i] = event[i];
    *size = sizeof(event);
    radio->event = NULL;
    radio->reset = 2;
    return 1;
}

static int64_t usb(void *state, uint64_t operation, uintptr_t a, uintptr_t b)
{
    (void)state;
    if (operation != Q9D_BT_USB_TRANSPORT) return -1;
    if (a == Q9_BT_USB_BIND) {
        const struct q9_bt_usb_interface interface = {
            .event = {16, 0x81, 1}, .acl_in = {64, 0x82, 0}, .acl_out = {64, 0x02, 0}
        };
        volatile struct q9_bt_usb_hci_io binding;
        binding.context = &radio;
        binding.command = command;
        binding.submit = submit;
        binding.complete = complete;
        const struct q9_bt_usb_hci_io io = binding;
        volatile struct q9_bt_usb_hci_sink sink_binding;
        sink_binding.context = &radio.port;
        sink_binding.event = q9_bt_usb_port_event;
        sink_binding.acl = q9_bt_usb_port_acl;
        const struct q9_bt_usb_hci_sink sink = sink_binding;
        radio.event = NULL;
        radio.reset = radio.ready_polls = 0;
        if (q9_bt_usb_hci_init(&radio.controller, &interface, &io, &sink)) return -1;
        radio.controller.lifetime = 1;
    }
    return q9_bt_usb_port_control(&radio.port, &radio.controller, a, b);
}

int64_t q9a_driver_dispatch(void *state, uint64_t operation, uintptr_t request, uintptr_t arg)
{
    (void)state;
    if (operation == Q9D_START) {
        volatile struct q9_bt_classic_runtime_config binding = {0};
        binding.usb.entry = usb;
        binding.input = &input;
        binding.context = &radio;
        binding.journal.read = read_slot;
        binding.journal.write = write_slot;
        binding.journal.remove = remove_slot;
        binding.open_key = open_key;
        binding.close_key = close_key;
        binding.random_pin = pin;
        binding.enter = lock;
        binding.leave = unlock;
        binding.millis = millis;
        const struct q9_bt_classic_runtime_config config = binding;
        return q9_bt_classic_runtime_init(&runtime, &config);
    }
    if (operation != Q9D_CONTROL) return -Q9_ERR_UNKSVC;
    int result = q9_bt_classic_runtime_control(&runtime, request, arg);
    ++radio.ticks;
    q9_bt_classic_runtime_host_step(&runtime);
    q9_bt_classic_runtime_usb_step(&runtime);
    return result;
}
