/* Exercise the upstream NimBLE host through Q9's worker and controller code.
 * The radio and machine-key source are simulated. No real keys are used. */
#include "../native_runtime.h"
#include "bond_fixture.h"
#include "../../../driver/bluetooth/usb_port.h"
#include "../../../include/q9errno.h"
#include <string.h>
#include "native_test.h"

static struct q9_bt_native_runtime runtime;
static struct q9_hid_input input;
static struct q9_bt_usb_hci hci;
static struct q9_bt_usb_port port;
static uint8_t *event_buffer;
static uint16_t opcode;
static uint32_t now, lock_depth;
static unsigned resets, commands, key_closes;
static int key_available, key_open;
static unsigned host_task, usb_task;
static void *task = &host_task;

static int send(void *context, uint8_t interface, const void *data, size_t size)
{
    (void)context;
    const uint8_t *bytes = data;
    assert(!interface && !opcode && size >= 3 && size == (size_t)bytes[2] + 3);
    opcode = bytes[0] | (uint16_t)bytes[1] << 8;
    ++commands;
    if (opcode == 0x0c03) ++resets;
    return 0;
}

static int submit(void *context, uint8_t address, void *data, size_t size)
{
    (void)context;
    if (address == 0x81) {
        assert(size == Q9_BT_HCI_EVENT_MAX);
        event_buffer = data;
    } else assert(address == 0x82 && size == Q9_BT_HCI_ACL_MAX);
    return 0;
}

static int complete(void *context, uint8_t address, size_t *actual)
{
    (void)context;
    if (address != 0x81 || !opcode) return 0;
    assert(event_buffer);
    uint8_t reply[70] = {14, 4, 1, (uint8_t)opcode, (uint8_t)(opcode >> 8), 0};
    unsigned length = 0;
    switch (opcode) {
    case 0x0c01: case 0x0c03: case 0x2001:
    case 0x200a: case 0x200c: case 0x2027: case 0x2029: case 0x202d: case 0x204e:
        break;
    case 0x1001: /* Controller version 4.2. */
        length = 8;
        reply[6] = 8;
        break;
    case 0x1002: /* Supported classic and LE HCI commands. */
        length = 64;
        break;
    case 0x1003:
        length = 8;
        reply[10] = 0x40;
        break;
    case 0x1009:
        length = 6;
        reply[6] = 1;
        reply[11] = 8;
        break;
    case 0x2002:
        length = 3;
        reply[6] = 27;
        reply[8] = 4;
        break;
    case 0x2003:
        length = 8;
        break;
    default:
#ifdef Q9_BT_TEST_NATIVE
        Q9_TEST_LOG("Unexpected HCI opcode");
        q9_putu32(1, opcode);
        q9_putln(1, "");
#else
        fprintf(stderr, "Unexpected HCI opcode %04x\n", opcode);
#endif
        assert(0);
        return -1;
    }
    reply[1] = (uint8_t)(4 + length);
    *actual = 6 + length;
    memcpy(event_buffer, reply, *actual);
    opcode = 0;
    return 1;
}

static int64_t control(void *context, uint64_t op, uintptr_t request, uintptr_t arg)
{
    assert(op == Q9D_BT_USB_TRANSPORT);
    return q9_bt_usb_port_control(context, &hci, request, arg);
}

static uint32_t millis(void *context) { (void)context; return now; }
static void *current_task(void *context) { (void)context; return task; }
static uint32_t enter(void *context) { (void)context; return lock_depth++; }
static void leave(void *context, uint32_t depth)
{ (void)context; assert(lock_depth == depth + 1); lock_depth = depth; }
static bool in_critical(void *context) { (void)context; return lock_depth != 0; }

static void wait(void *context)
{
    (void)context;
    assert(task == &host_task && !lock_depth);
    task = &usb_task;
    q9_bt_native_usb_step(&runtime);
    ++now;
    task = &host_task;
}

static int open_key(void *context, struct q9_bt_bond_crypto *crypto)
{
    (void)context;
    if (!key_available) return -1;
    assert(!key_open);
    key_open = 1;
    *crypto = (struct q9_bt_bond_crypto){NULL, fixture_seal, fixture_unseal};
    return 0;
}
static void close_key(void *context)
{ (void)context; assert(key_open); key_open = 0; ++key_closes; }
static int read_slot(void *context, unsigned index, uint8_t *data, size_t capacity)
{ (void)context; (void)index; (void)data; (void)capacity; assert(key_open); return 0; }
static int write_slot(void *context, unsigned index, const uint8_t *data, size_t size)
{ (void)context; (void)index; (void)data; (void)size; assert(0); return -1; }
static int remove_slot(void *context, unsigned index)
{ (void)context; (void)index; assert(0); return -1; }
static int passkey(void *context, uint32_t *value)
{ (void)context; (void)value; assert(0); return -1; }

static void step(void)
{
    q9_bt_native_host_step(&runtime);
    wait(NULL);
}

static int status(void)
{ return q9_bt_native_runtime_control(&runtime, Q9_BT_DEVICE_POLL, 0); }

Q9_TEST_PROGRAM
{
    Q9_TEST_BEGIN;
    const struct q9_bt_usb_interface interface = {
        .event = {.address = 0x81, .packet = Q9_BT_HCI_EVENT_MAX},
        .acl_in = {.address = 0x82, .packet = 64},
        .acl_out = {.address = 2, .packet = 64}
    };
    const struct q9_bt_usb_hci_io io = {NULL, send, submit, complete};
    const struct q9_bt_usb_hci_sink sink = {&port, q9_bt_usb_port_event, q9_bt_usb_port_acl};
    assert(!q9_bt_usb_hci_init(&hci, &interface, &io, &sink));
    hci.lifetime = 1;
    const struct q9_bt_native_config config = {
        .scheduler = {NULL, millis, current_task, enter, leave, in_critical, wait},
        .usb = {&port, control}, .input = &input, .journal = {NULL, read_slot, write_slot, remove_slot},
        .open_key = open_key, .close_key = close_key, .passkey = passkey
    };
    assert(!q9_bt_native_runtime_init(&runtime, &config));
    assert(!q9_bt_native_runtime_control(&runtime, Q9_BT_DEVICE_ACQUIRE, Q9_BT_WORKER_PROTOCOL));
    step();
    assert(status() == -Q9_ERR_NOTRDY && !commands);
    assert(!q9_bt_native_runtime_control(&runtime, Q9_BT_DEVICE_RELEASE, 0));
    step();

    key_available = 1;
    for (unsigned run = 0; run < 2; ++run) {
        assert(!q9_bt_native_runtime_control(&runtime, Q9_BT_DEVICE_ACQUIRE, Q9_BT_WORKER_PROTOCOL));
        for (unsigned i = 0; i < 10 && status() == Q9_BT_DEVICE_IDLE; ++i) step();
        assert(status() == Q9_BT_DEVICE_READY && key_open && runtime.host.synced);
        assert(!q9_bt_native_runtime_control(&runtime, Q9_BT_DEVICE_RELEASE, 0));
        for (unsigned i = 0; i < 10 && key_open; ++i) step();
        assert(!key_open && !port.client.event);
        /* A stopped adapter may be reused by a fresh worker. */
        assert(!q9_bt_usb_hci_init(&hci, &interface, &io, &sink));
        hci.lifetime = run + 2;
    }
    assert(commands >= 18 && resets >= 2 && key_closes == 2);
    Q9_TEST_LOG("PASS upstream NimBLE native worker start, HCI sync, protected-key gate, stop and restart");
    return 0;
}
