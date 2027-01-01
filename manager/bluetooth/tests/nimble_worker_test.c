#include "../nimble_device.h"
#include "bond_fixture.h"
#include "../../../include/q9filejob.h"
#include "../../../include/q9errno.h"
#include "host/ble_hs.h"
#include "host/ble_sm.h"
#include "host/ble_store.h"
#include "os/os_mbuf.h"
#include "native_test.h"

static struct q9_bt_nimble_device device;
static struct q9_bt_nimble_worker *const worker = &device.worker;
static uint8_t slots[2][Q9_BT_BOND_IMAGE];
static size_t sizes[2];
static struct q9_hid_input input;
static const struct q9_bt_identity keyboard = {0, {1, 2, 3, 4, 5, 6}};
static struct ble_gap_conn_desc conn;
static ble_gap_event_fn *callback;
static void *gap_arg;
static unsigned initiated, committed, injected, terminated, purged;
static int has_key;
static const struct q9_hog_characteristics handles = {3, 5, 6, 0, 0};
static struct q9_bt_nimble_subscription *subscribe_request;

int ble_gap_conn_find(uint16_t id, struct ble_gap_conn_desc *out)
{
    assert(id == 0);
    *out = conn;
    return 0;
}

int ble_gap_connect(uint8_t own_type, const ble_addr_t *address, int32_t time,
                    const struct ble_gap_conn_params *params, ble_gap_event_fn *cb, void *arg)
{
    assert(own_type == 0 && address->val[0] == 1 && time && !params);
    callback = cb;
    gap_arg = arg;
    conn = (struct ble_gap_conn_desc){.peer_id_addr = *address};
    return 0;
}

int ble_gap_security_initiate(uint16_t connection)
{
    assert(connection == 0);
    ++initiated;
    return 0;
}

int ble_gap_conn_cancel(void) { assert(0); return -1; }
int ble_gap_terminate(uint16_t connection, uint8_t reason)
{
    assert(connection == 0 && reason == BLE_ERR_REM_USER_CONN_TERM);
    ++terminated;
    return 0;
}

int ble_sm_inject_io(uint16_t connection, struct ble_sm_io *io)
{
    assert(connection == 0 && io->action == BLE_SM_IOACT_DISP && io->passkey == 123456);
    ++injected;
    return 0;
}

int ble_store_read_peer_sec(const struct ble_store_key_sec *key, struct ble_store_value_sec *value)
{
    assert(key->peer_addr.val[0] == 1);
    value->ltk_present = has_key;
    return has_key ? 0 : BLE_HS_ENOENT;
}

int ble_store_util_delete_peer(const ble_addr_t *address)
{
    assert(address->val[0] == 1);
    has_key = 0;
    ++purged;
    return 0;
}

int q9_bt_nimble_load_bonds(const struct q9_bt_bonds *store)
{
    has_key = store->count != 0;
    return 0;
}

int q9_bt_nimble_save_bond(struct q9_bt_bonds *store, const struct q9_bt_identity *id, int authenticated)
{
    assert(!store->count && authenticated);
    const struct q9_bt_bond entry = {.identity = *id, .authenticated = authenticated, .length = 1, .data = {42}};
    assert(!q9_bt_bonds_put(store, &entry));
    ++committed;
    return 0;
}

int q9_bt_nimble_forget_bond(struct q9_bt_bonds *store, const struct q9_bt_identity *id)
{ (void)store; (void)id; assert(0); return -1; }

int q9_bt_nimble_discover_hid(struct q9_bt_nimble_hid *request, uint16_t connection, uint32_t session,
                              q9_bt_nimble_hid_done done, void *context)
{
    (void)request;
    assert(connection == 0 && conn.sec_state.encrypted && conn.sec_state.bonded);
    done(context, session, &handles);
    return 0;
}

int q9_bt_nimble_subscribe(struct q9_bt_nimble_subscription *request, uint16_t connection,
                           uint32_t session, const struct q9_hog_characteristics *found,
                           q9_bt_nimble_subscribed done, void *context)
{
    assert(connection == 0 && found->keyboard_cccd == 6);
    *request = (struct q9_bt_nimble_subscription){.done = done, .session = session, .context = context};
    subscribe_request = request;
    return 0;
}

int os_mbuf_copydata(const struct os_mbuf *buffer, int offset, int length, void *dest)
{
    assert(offset == 0 && length == 8);
    for (int i = 0; i < length; ++i) ((uint8_t *)dest)[i] = buffer->om_data[i];
    return 0;
}

static int key_present, key_open, host, stopping, synced, held;
extern int64_t q9a_driver_dispatch(void *, uint64_t, uintptr_t, uintptr_t);

static int read_slot(void *context, unsigned index, uint8_t *data, size_t capacity)
{
    (void)context;
    assert(key_open && sizes[index] <= capacity);
    for (size_t i = 0; i < sizes[index]; ++i) data[i] = slots[index][i];
    return (int)sizes[index];
}

static int write_slot(void *context, unsigned index, const uint8_t *data, size_t length)
{
    (void)context;
    assert(key_open && length <= sizeof(slots[index]));
    for (size_t i = 0; i < length; ++i) slots[index][i] = data[i];
    sizes[index] = length;
    return 0;
}

static int remove_slot(void *context, unsigned index)
{
    (void)context;
    assert(key_open);
    sizes[index] = 0;
    return 0;
}

static int open_key(void *context, struct q9_bt_bond_crypto *crypto)
{
    (void)context;
    assert(!held && !key_open);
    if (!key_present) return -1;
    key_open = 1;
    *crypto = (struct q9_bt_bond_crypto){NULL, fixture_seal, fixture_unseal};
    return 0;
}

static void close_key(void *context)
{
    (void)context;
    assert(!held && !host && key_open);
    key_open = 0;
}

static int start_host(void *context)
{
    (void)context;
    assert(!held && key_open && !host);
    host = 1;
    return 0;
}

static int poll_host(void *context)
{
    (void)context;
    assert(!held && host);
    return synced;
}

static int stop_host(void *context)
{
    (void)context;
    assert(!held && host && key_open);
    if (!stopping++) return 1;
    stopping = host = has_key = 0;
    return 0;
}

static int passkey(void *context, uint32_t *value)
{ (void)context; assert(!held); *value = 123456; return 0; }

static uint32_t lock(void *context)
{ (void)context; assert(!held); held = 1; return 0; }

static void unlock(void *context, uint32_t state)
{ (void)context; assert(held && !state); held = 0; }

static int64_t controller(void *context, uint64_t op, uintptr_t request, uintptr_t argument)
{
    assert(op == Q9D_CONTROL);
    return q9_bt_nimble_device_control(context, request, argument);
}

static int job(struct q9a_rfm_job operation)
{
    assert(!q9a_driver_dispatch(NULL, Q9D_FILE_JOB, (uintptr_t)&operation, sizeof(operation)));
    assert(operation.done);
    return operation.result;
}

static int attach(void)
{
    char path[] = Q9_BT_DEVICE;
    return job((struct q9a_rfm_job){.operation = Q9R_OPEN, .mode = 3,
                                  .name = path, .name_size = sizeof(path)});
}

static int acquire(void)
{
    uint8_t protocol = Q9_BT_WORKER_PROTOCOL;
    return job((struct q9a_rfm_job){.operation = Q9R_WRITE, .data = &protocol, .data_size = 1});
}

static int poll(void)
{
    uint8_t value = 0;
    int received = job((struct q9a_rfm_job){.operation = Q9R_READ, .data = &value, .data_size = 1});
    return received == 1 ? value : received;
}

static void release(void)
{
    assert(!job((struct q9a_rfm_job){.operation = Q9R_CLOSE}));
}

static void gap(uint8_t type, unsigned tick)
{
    struct ble_gap_event event = {.type = type};
    if (type == BLE_GAP_EVENT_PASSKEY_ACTION) event.passkey.params.action = BLE_SM_IOACT_DISP;
    if (type == BLE_GAP_EVENT_DISCONNECT) event.disconnect.conn = conn;
    assert(!callback(&event, gap_arg));
    assert(!q9_bt_nimble_worker_poll(worker, tick));
}

static void encrypted(unsigned tick)
{
    conn.sec_state.encrypted = conn.sec_state.authenticated = conn.sec_state.bonded = 1;
    has_key = 1;
    gap(BLE_GAP_EVENT_ENC_CHANGE, tick);
}

static void confirm_subscription(int status, unsigned tick)
{
    assert(subscribe_request && subscribe_request->done);
    struct q9_bt_nimble_subscription *request = subscribe_request;
    q9_bt_nimble_subscribed done = request->done;
    request->done = NULL;
    subscribe_request = NULL;
    done(request->context, request->session, status);
    assert(!q9_bt_nimble_worker_poll(worker, tick));
}

static uint32_t begin_pairing(unsigned tick)
{
    assert(!q9_bt_pair(&worker->service, &keyboard, tick));
    gap(BLE_GAP_EVENT_CONNECT, tick + 1);
    gap(BLE_GAP_EVENT_PASSKEY_ACTION, tick + 2);
    uint32_t session = worker->service.last_session;
    enum q9_bt_pair_kind kind;
    uint32_t number;
    assert(q9_bt_pending(&worker->service, session, &kind, &number) &&
           kind == Q9_BT_DISPLAY_PASSKEY && number == 123456);
    assert(!q9_bt_reply(&worker->service, session, 1, 0));
    encrypted(tick + 3);
    return session;
}

Q9_TEST_PROGRAM
{
    Q9_TEST_BEGIN;
    const struct q9_bt_nimble_platform platform = {
        .input = &input, .journal = {NULL, read_slot, write_slot, remove_slot},
        .open_key = open_key, .close_key = close_key, .start_host = start_host,
        .poll_host = poll_host, .stop_host = stop_host, .passkey = passkey,
        .lock = lock, .unlock = unlock
    };
    assert(!q9_bt_nimble_device_init(&device, &platform));
    const struct q9_local_manager_config config = {.abi = Q9_LOCAL_MANAGER_ABI, .driver = {&device, controller}};
    assert(!q9a_driver_dispatch(NULL, Q9D_START, (uintptr_t)&config, sizeof(config)));
    assert(!attach() && acquire() == 1);
    q9_bt_nimble_device_step(&device, 0);
    assert(poll() == -Q9_ERR_NOTRDY && !host);
    release();
    q9_bt_nimble_device_step(&device, 0);
    key_present = 1;
    assert(!attach() && acquire() == 1);
    q9_bt_nimble_device_step(&device, 0);
    assert(poll() == Q9_BT_DEVICE_IDLE && host);
    synced = 1;
    q9_bt_nimble_device_step(&device, 0);
    assert(poll() == Q9_BT_DEVICE_READY);
    uint32_t session = begin_pairing(0);
    static const uint8_t report[8] = {0, 0, 4};
    assert(!q9_bt_notification(&worker->service, session, 5, report, 8, 4) && !committed);
    confirm_subscription(-1, 5);
    gap(BLE_GAP_EVENT_DISCONNECT, 6);
    assert(!committed && purged == 1 && terminated == 1);

    (void)begin_pairing(7);
    confirm_subscription(0, 11);
    assert(device.runtime.bonds.count == 1 && committed == 1 && sizes[device.runtime.bonds.slot]);
    struct {
        struct os_mbuf packet;
        struct os_mbuf_pkthdr header;
    } payload = {.packet.om_data = (uint8_t *)report, .header.omp_len = sizeof(report)};
    struct ble_gap_event input_event = {.type = BLE_GAP_EVENT_NOTIFY_RX};
    input_event.notify_rx.om = &payload.packet;
    input_event.notify_rx.attr_handle = 5;
    conn.sec_state.encrypted = 0;
    assert(!callback(&input_event, gap_arg) && !q9_bt_nimble_worker_poll(worker, 12));
    assert(q9_hid_getchar(&input) == -1);
    conn.sec_state.encrypted = 1;
    assert(!callback(&input_event, gap_arg) && !q9_bt_nimble_worker_poll(worker, 12));
    assert(q9_hid_getchar(&input) == 'a');
    gap(BLE_GAP_EVENT_DISCONNECT, 13);
    release();
    q9_bt_nimble_device_step(&device, 14);
    assert(stopping && key_open);
    assert(!attach() && acquire() == -Q9_ERR_DEVBSY);
    release();
    q9_bt_nimble_device_step(&device, 15);
    assert(!host && !key_open && !device.runtime.bonds.count);
    assert(!attach() && acquire() == 1);
    q9_bt_nimble_device_step(&device, 0);
    assert(poll() == Q9_BT_DEVICE_READY && has_key && device.runtime.bonds.count == 1);
    gap(BLE_GAP_EVENT_CONNECT, 1);
    encrypted(2);
    confirm_subscription(0, 3);
    assert(initiated == 3 && injected == 2 && committed == 1 && purged == 1);
    Q9_TEST_LOG("PASS Bluetooth IOMan to NimBLE, protected provider gate, subscription rollback and bonded reconnect");
    return 0;
}
