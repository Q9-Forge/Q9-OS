#include "q9bluetooth.h"
#include "q9errno.h"
#include "q9filejob.h"
#include "../hci_path.h"
#include "../../../driver/bluetooth/usb_port.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

extern int64_t q9a_driver_dispatch(void *, uint64_t, uintptr_t, uintptr_t);
static unsigned protected_key, acquired, released;

static int64_t device(void *context, uint64_t op, uintptr_t command, uintptr_t arg)
{
    (void)context;
    assert(op == Q9D_CONTROL);
    switch (command) {
    case Q9_BT_DEVICE_ACQUIRE:
        assert(arg == Q9_BT_WORKER_PROTOCOL);
        if (!protected_key) return -Q9_ERR_NOTRDY;
        ++acquired;
        return 0;
    case Q9_BT_DEVICE_POLL:
        assert(acquired == released + 1);
        return Q9_BT_DEVICE_READY;
    case Q9_BT_DEVICE_RELEASE:
        ++released;
        return 0;
    default:
        assert(0);
        return -1;
    }
}

static int job(struct q9a_rfm_job value)
{
    assert(!q9a_driver_dispatch(NULL, Q9D_FILE_JOB, (uintptr_t)&value, sizeof(value)));
    assert(value.done);
    return value.result;
}

struct raw_hci_fixture {
    struct q9_bt_usb_port port;
    struct q9_bt_usb_hci hci;
    uint8_t *event_buffer;
    unsigned event_ready, commands, mouse_reports, mouse_releases;
};

static int raw_command(void *context, uint8_t interface, const void *data, size_t size)
{
    struct raw_hci_fixture *fixture = context;
    assert(!interface && size == 3 && !memcmp(data, "\x03\x0c\x00", size));
    ++fixture->commands;
    return 0;
}

static int raw_submit(void *context, uint8_t endpoint, void *buffer, size_t capacity)
{
    struct raw_hci_fixture *fixture = context;
    if (endpoint == 0x81) {
        assert(capacity >= 6);
        fixture->event_buffer = buffer;
    }
    return 0;
}

static int raw_complete(void *context, uint8_t endpoint, size_t *size)
{
    struct raw_hci_fixture *fixture = context;
    if (endpoint != 0x81 || !fixture->event_ready) return 0;
    memcpy(fixture->event_buffer, "\x0e\x04\x01\x03\x0c\x00", 6);
    fixture->event_ready = 0;
    *size = 6;
    return 1;
}

static int64_t raw_driver(void *context, uint64_t op, uintptr_t command, uintptr_t arg)
{
    struct raw_hci_fixture *fixture = context;
    if (op == Q9D_POLL) return 0;
    assert(op == Q9D_BT_USB_TRANSPORT);
    if (command == Q9_BT_USB_MOUSE) {
        assert(!memcmp((const void *)arg, "\x01\x05\xfd\x02", 4));
        ++fixture->mouse_reports;
        return 0;
    }
    if (command == Q9_BT_USB_RELEASE_MOUSE) {
        ++fixture->mouse_releases;
        return 0;
    }
    return q9_bt_usb_port_control(&fixture->port, &fixture->hci, command, arg);
}

static void test_raw_hci(void)
{
    struct raw_hci_fixture fixture = {0};
    const struct q9_bt_usb_hci_io io = {&fixture, raw_command, raw_submit, raw_complete};
    const struct q9_bt_usb_hci_sink sink = {&fixture.port, q9_bt_usb_port_event, q9_bt_usb_port_acl};
    const struct q9_bt_usb_interface interface = {
        .event = {16, 0x81, 1}, .acl_in = {64, 0x82, 0}, .acl_out = {64, 2, 0}
    };
    assert(!q9_bt_usb_hci_init(&fixture.hci, &interface, &io, &sink));
    fixture.hci.lifetime = 1;
    struct q9_bt_hci_path path;
    const struct q9a_driver_instance instance = {&fixture, raw_driver};
    assert(!q9_bt_hci_path_start(&path, &instance));
    uint8_t incoming[Q9_BT_FRAME_SIZE];
    assert(q9_bt_hci_path_read(&path, incoming, sizeof(incoming)) == 1 && incoming[0] == Q9_BT_FRAME_READY);
    const uint8_t command[] = {Q9_BT_FRAME_COMMAND, 3, 12, 0};
    assert(q9_bt_hci_path_write(&path, command, sizeof(command)) == sizeof(command));
    assert(q9_bt_hci_path_write(&path, command, sizeof(command)) == -Q9_ERR_EAGAIN);
    fixture.event_ready = 1;
    assert(q9_bt_hci_path_read(&path, incoming, sizeof(incoming)) == 7 && incoming[0] == Q9_BT_FRAME_EVENT);
    assert(q9_bt_hci_path_write(&path, command, sizeof(command)) == sizeof(command) && fixture.commands == 2);
    const uint8_t movement[] = {Q9_BT_FRAME_MOUSE, 1, 5, 0xfd, 2};
    const uint8_t release[] = {Q9_BT_FRAME_RELEASE_MOUSE};
    assert(q9_bt_hci_path_write(&path, movement, sizeof(movement)) == sizeof(movement));
    assert(q9_bt_hci_path_write(&path, release, sizeof(release)) == sizeof(release));
    assert(fixture.mouse_reports == 1 && fixture.mouse_releases == 1);
    q9_bt_hci_path_stop(&path);
    puts("PASS shared Bluetooth command credits, mouse reports and release through /bt0");
}

int main(void)
{
    struct q9_local_manager_config config = {.abi = Q9_LOCAL_MANAGER_ABI, .driver = {NULL, device}};
    assert(!q9a_driver_dispatch(NULL, Q9D_START, (uintptr_t)&config, sizeof(config)));
    char name[] = Q9_BT_DEVICE;
    struct q9a_rfm_job open = {
        .operation = Q9R_OPEN, .path = 3, .name = name, .name_size = sizeof(name),
        .mode = 3, .owner = 1U << 16
    };
    assert(job(open) == -Q9_ERR_PERMIT);
    open.owner = 0;
    assert(!job(open));
    open.path = 4;
    assert(job(open) == -Q9_ERR_DEVBSY);

    unsigned char protocol = 0, status = 0;
    struct q9a_rfm_job start = {.operation = Q9R_WRITE, .path = 3, .data = &protocol, .data_size = 1};
    struct q9a_rfm_job step = {.operation = Q9R_READ, .path = 3, .data = &status, .data_size = 1};
    assert(job(start) == -Q9_ERR_PARAM);
    protocol = Q9_BT_WORKER_PROTOCOL;
    assert(job(start) == -Q9_ERR_NOTRDY && !acquired);
    assert(job(step) == -Q9_ERR_NOTRDY);
    protected_key = 1;
    assert(job(start) == 1 && acquired == 1);
    assert(job(start) == -Q9_ERR_DEVBSY);
    step.owner = 1U << 16;
    assert(job(step) == -Q9_ERR_PERMIT);
    step.owner = 0;
    assert(job(step) == 1 && status == Q9_BT_DEVICE_READY);
    assert(!job((struct q9a_rfm_job){.operation = Q9R_CLOSE_MASK, .value = 1U << 3}));
    assert(released == 1 && job(step) == -Q9_ERR_BPNUM);
    assert(!job(open));
    start.path = 4;
    assert(job(start) == 1);
    assert(!job((struct q9a_rfm_job){.operation = Q9R_CLOSE, .path = 4}));
    assert(acquired == 2 && released == 2);

    open.path = 5;
    open.mode = 2;
    open.owner = 1U << 16;
    assert(job(open) == -Q9_ERR_PERMIT);
    open.owner = 0;
    assert(!job(open));
    uint8_t key[Q9_BT_VAULT_KEY_SIZE], copy[Q9_BT_VAULT_KEY_SIZE];
    for (unsigned i = 0; i < sizeof(key); ++i) key[i] = (uint8_t)(i ^ 0x5a);
    assert(job((struct q9a_rfm_job){.operation = Q9R_WRITE, .path = 5,
        .data = key, .data_size = sizeof(key)}) == sizeof(key));
    for (unsigned i = 0; i < sizeof(key); ++i) assert(!key[i]);
    assert(job((struct q9a_rfm_job){.operation = Q9R_WRITE, .path = 5,
        .data = key, .data_size = sizeof(key)}) == -Q9_ERR_DEVBSY);
    open.path = 6;
    open.mode = 1;
    assert(!job(open));
    step.path = 6;
    assert(job(step) == 1 && status == Q9_BT_VAULT_QUEUED);
    assert(job((struct q9a_rfm_job){.operation = Q9R_READ, .path = 6,
        .data = copy, .data_size = sizeof(copy)}) == -Q9_ERR_BMODE);
    open.path = 4;
    open.mode = 3;
    assert(!job(open));
    struct q9a_rfm_job take = {.operation = Q9R_READ, .path = 4,
                              .data = copy, .data_size = sizeof(copy)};
    assert(job(take) == sizeof(copy));
    for (unsigned i = 0; i < sizeof(copy); ++i) assert(copy[i] == (uint8_t)(i ^ 0x5a));
    assert(job(take) == -Q9_ERR_NOTRDY);
    assert(job(step) == 1 && status == Q9_BT_VAULT_LOADED);
    assert(!job((struct q9a_rfm_job){.operation = Q9R_CLOSE_MASK, .value = 1U << 4}));
    assert(job(step) == 1 && status == Q9_BT_VAULT_WAITING);
    puts("PASS volatile Bluetooth unlock mailbox, privileged delivery, and one-time consumption");
    puts("PASS Bluetooth IOMan privilege, startup prerequisite, worker polling, and path release");
    test_raw_hci();
}
