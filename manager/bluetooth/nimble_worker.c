#include "nimble_worker.h"
#include "host/ble_hs.h"
#include "host/ble_sm.h"
#include "host/ble_store.h"
#include "os/os_mbuf.h"
#include <string.h>

enum { CONNECTED, CHALLENGE, SECURED, DISCOVERED, SUBSCRIBED, DISCONNECTED, INPUT };

static void post(struct q9_bt_nimble_link *link, struct q9_bt_nimble_event event)
{
    struct q9_bt_nimble_worker *worker = link->worker;
    if (worker->failed || link->cancelled) return;
    if (worker->count == Q9_BT_NIMBLE_EVENTS) {
        worker->failed = 1;
        return;
    }
    event.session = link->session;
    unsigned index = (worker->read + worker->count) % Q9_BT_NIMBLE_EVENTS;
    worker->events[index] = event;
    ++worker->count;
}

static struct q9_bt_nimble_link *find_link(struct q9_bt_nimble_worker *worker, uint32_t session)
{
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i)
        if (worker->links[i].session == session) return &worker->links[i];
    return NULL;
}

static ble_addr_t nimble_address(const struct q9_bt_identity *id)
{
    ble_addr_t address = {.type = id->type};
    memcpy(address.val, id->address, sizeof(address.val));
    return address;
}

static void release_link(struct q9_bt_nimble_link *link)
{
    if (link->connecting || link->connected || link->discovery.done || link->subscription.done) return;
    if (link->provisional) {
        ble_addr_t address = nimble_address(&link->resolved);
        if (!q9_bt_bonds_find(link->worker->store, &link->resolved) &&
            ble_store_util_delete_peer(&address)) link->worker->failed = 1;
    }
    *link = (struct q9_bt_nimble_link){0};
}

static int read_identity(struct q9_bt_identity *id, const ble_addr_t *address)
{
    if (address->type > BLE_ADDR_RANDOM_ID) return -1;
    id->type = address->type & 1;
    memcpy(id->address, address->val, sizeof(id->address));
    return 0;
}

static struct q9_bt_nimble_event security_result(struct q9_bt_nimble_link *link, int status)
{
    struct q9_bt_nimble_event event = {.type = SECURED};
    struct ble_gap_conn_desc descriptor;
    if (status || ble_gap_conn_find(link->connection, &descriptor) ||
        read_identity(&event.identity, &descriptor.peer_id_addr)) return event;
    link->resolved = event.identity;
    event.secured = descriptor.sec_state.encrypted;
    event.bonded = descriptor.sec_state.bonded;
    event.authenticated = descriptor.sec_state.authenticated;
    return event;
}

static void challenge(struct q9_bt_nimble_link *link, unsigned action, uint32_t number)
{
    struct q9_bt_nimble_event event = {.type = CHALLENGE};
    if (!link->pairing || link->challenged) goto invalid;
    if (action == BLE_SM_IOACT_DISP) {
        if (link->worker->passkey(link->worker->random_context, &number) || number > 999999)
            goto invalid;
        event.kind = Q9_BT_DISPLAY_PASSKEY;
    } else if (action == BLE_SM_IOACT_INPUT) {
        event.kind = Q9_BT_ENTER_PASSKEY;
    } else if (action == BLE_SM_IOACT_NUMCMP && number <= 999999) {
        event.kind = Q9_BT_COMPARE_NUMBER;
    } else goto invalid;
    event.passkey = number;
    link->action = action;
    link->challenged = 1;
    post(link, event);
    return;

invalid:
    post(link, (struct q9_bt_nimble_event){.type = SECURED});
}

static void terminate(struct q9_bt_nimble_link *link)
{
    int status = ble_gap_terminate(link->connection, BLE_ERR_REM_USER_CONN_TERM);
    if (status && status != BLE_HS_EALREADY) link->worker->failed = 1;
}

static int gap_event(struct ble_gap_event *event, void *context)
{
    struct q9_bt_nimble_link *link = context;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        link->connecting = 0;
        if (event->connect.status) {
            post(link, (struct q9_bt_nimble_event){.type = CONNECTED, .status = -1});
            release_link(link);
            break;
        }
        link->connection = event->connect.conn_handle;
        link->connected = 1;
        if (link->cancelled) terminate(link);
        else post(link, (struct q9_bt_nimble_event){.type = CONNECTED});
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        if (link->provisional)
            (void)read_identity(&link->resolved, &event->disconnect.conn.peer_id_addr);
        link->connected = 0;
        post(link, (struct q9_bt_nimble_event){.type = DISCONNECTED});
        release_link(link);
        break;
    case BLE_GAP_EVENT_ENC_CHANGE: {
        struct q9_bt_nimble_event security = security_result(link, event->enc_change.status);
        if (link->pairing && !link->challenged && security.secured &&
            security.bonded && !security.authenticated) {
            /* NimBLE completes Just Works without an I/O callback. Require
             * local consent before discovery or retaining its RAM bond. */
            link->waiting_consent = link->challenged = 1;
            post(link, (struct q9_bt_nimble_event){.type = CHALLENGE, .kind = Q9_BT_JUST_WORKS});
        } else post(link, security);
        break;
    }
    case BLE_GAP_EVENT_PASSKEY_ACTION:
        challenge(link, event->passkey.params.action, event->passkey.params.numcmp);
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING:
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    case BLE_GAP_EVENT_NOTIFY_RX: {
        struct os_mbuf *packet = event->notify_rx.om;
        if (!packet || event->notify_rx.indication || link->cancelled ||
            event->notify_rx.conn_handle != link->connection) break;
        struct ble_gap_conn_desc descriptor;
        if (ble_gap_conn_find(link->connection, &descriptor) ||
            !descriptor.sec_state.encrypted || !descriptor.sec_state.bonded) break;
        uint16_t length = OS_MBUF_PKTLEN(packet);
        struct q9_bt_nimble_event input = {.type = INPUT, .attr = event->notify_rx.attr_handle};
        if ((length == Q9_HOG_MOUSE_REPORT_BYTES || length == Q9_HOG_KEYBOARD_REPORT_BYTES) &&
            !os_mbuf_copydata(packet, 0, length, input.input)) {
            input.length = length;
            post(link, input);
        }
        break;
    }
    default:
        break;
    }
    return 0;
}

static int connect_peer(void *context, uint32_t session, const struct q9_bt_identity *identity)
{
    struct q9_bt_nimble_worker *worker = context;
    if (identity->type > 1) return -1;
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i) {
        struct q9_bt_nimble_link *link = &worker->links[i];
        if (link->session) continue;
        *link = (struct q9_bt_nimble_link){
            .worker = worker, .session = session, .requested = *identity, .resolved = *identity, .connecting = 1
        };
        ble_addr_t address = nimble_address(identity);
        if (!ble_gap_connect(worker->address_type, &address, 14000, NULL, gap_event, link)) return 0;
        *link = (struct q9_bt_nimble_link){0};
        break;
    }
    return -1;
}

static int secure_peer(void *context, uint32_t session, int pairing)
{
    struct q9_bt_nimble_link *link = find_link(context, session);
    if (!link || !link->connected) return -1;
    struct ble_gap_conn_desc descriptor;
    struct q9_bt_identity resolved;
    if (ble_gap_conn_find(link->connection, &descriptor) ||
        read_identity(&resolved, &descriptor.peer_id_addr) || resolved.type != link->requested.type ||
        memcmp(resolved.address, link->requested.address, sizeof(resolved.address))) return -1;
    link->resolved = resolved;
    struct ble_store_key_sec key = {.peer_addr = descriptor.peer_id_addr};
    struct ble_store_value_sec record = {0};
    int status = ble_store_read_peer_sec(&key, &record);
    int has_key = record.ltk_present;
    volatile uint8_t *bytes = (volatile uint8_t *)&record;
    for (size_t i = 0; i < sizeof(record); ++i) bytes[i] = 0;
    if (pairing ? status != BLE_HS_ENOENT : status || !has_key) return -1;
    link->pairing = link->provisional = pairing;
    return ble_gap_security_initiate(link->connection);
}

static int answer_peer(void *context, uint32_t session, int accept, uint32_t passkey)
{
    struct q9_bt_nimble_link *link = find_link(context, session);
    if (!link || !link->connected || !link->pairing || !link->challenged || passkey > 999999)
        return -1;
    if (!accept) return 0; /* Service disconnects and discards the provisional bond. */
    if (link->waiting_consent) {
        link->waiting_consent = 0;
        post(link, security_result(link, 0));
        return 0;
    }
    struct ble_sm_io io = {.action = link->action};
    if (io.action == BLE_SM_IOACT_NUMCMP) io.numcmp_accept = 1;
    else io.passkey = passkey;
    return ble_sm_inject_io(link->connection, &io);
}

static void disconnect_peer(void *context, uint32_t session)
{
    struct q9_bt_nimble_link *link = find_link(context, session);
    if (!link || link->cancelled) return;
    link->cancelled = 1;
    if (link->connecting) {
        if (ble_gap_conn_cancel()) link->worker->failed = 1;
    } else if (link->connected) {
        terminate(link);
    } else release_link(link);
}

static void discovered(void *context, uint32_t session, const struct q9_hog_characteristics *handles)
{
    struct q9_bt_nimble_link *link = context;
    if (session != link->session) return;
    struct q9_bt_nimble_event event = {.type = DISCOVERED, .status = handles ? 0 : -1};
    if (handles) event.handles = *handles;
    post(link, event);
    release_link(link);
}

static int discover_hid(void *context, uint32_t session)
{
    struct q9_bt_nimble_link *link = find_link(context, session);
    if (!link || !link->connected) return -1;
    return q9_bt_nimble_discover_hid(&link->discovery, link->connection, session, discovered, link);
}

static void subscribed(void *context, uint32_t session, int status)
{
    struct q9_bt_nimble_link *link = context;
    if (session != link->session) return;
    post(link, (struct q9_bt_nimble_event){.type = SUBSCRIBED, .status = status});
    release_link(link);
}

static int subscribe_hid(void *context, uint32_t session, const struct q9_hog_characteristics *handles)
{
    struct q9_bt_nimble_link *link = find_link(context, session);
    if (!link || !link->connected) return -1;
    return q9_bt_nimble_subscribe(&link->subscription, link->connection, session, handles, subscribed, link);
}

static int lookup_bond(void *context, const struct q9_bt_identity *identity, int *authenticated)
{
    const struct q9_bt_nimble_worker *worker = context;
    const struct q9_bt_bond *bond = q9_bt_bonds_find(worker->store, identity);
    if (!bond) return 0;
    *authenticated = bond->authenticated;
    return 1;
}

static int bond_at(void *context, unsigned index, struct q9_bt_identity *identity)
{
    const struct q9_bt_nimble_worker *worker = context;
    if (index >= worker->store->count) return 0;
    *identity = worker->store->entries[index].identity;
    return 1;
}

static int commit_bond(void *context, uint32_t session, const struct q9_bt_identity *identity,
                       int authenticated)
{
    struct q9_bt_nimble_worker *worker = context;
    struct q9_bt_nimble_link *link = find_link(worker, session);
    if (!link || !link->connected ||
        q9_bt_nimble_save_bond(worker->store, identity, authenticated)) return -1;
    link->pairing = link->provisional = 0;
    return 0;
}

static int forget_bond(void *context, const struct q9_bt_identity *identity)
{
    struct q9_bt_nimble_worker *worker = context;
    return q9_bt_nimble_forget_bond(worker->store, identity);
}

int q9_bt_nimble_worker_start(struct q9_bt_nimble_worker *worker, struct q9_hid_input *input,
                              struct q9_bt_bonds *store, uint8_t address_type,
                              int (*passkey)(void *, uint32_t *), void *random_context, uint32_t now)
{
    if (!worker || !input || !store || !store->crypto.unseal || !passkey ||
        address_type > BLE_OWN_ADDR_RPA_RANDOM_DEFAULT || q9_bt_nimble_load_bonds(store)) return -1;
    *worker = (struct q9_bt_nimble_worker){
        .store = store, .address_type = address_type, .passkey = passkey, .random_context = random_context
    };
    const struct q9_bt_backend backend = {
        .context = worker, .connect = connect_peer, .secure = secure_peer, .answer = answer_peer,
        .discover_hid = discover_hid, .disconnect = disconnect_peer, .subscribe_hid = subscribe_hid,
        .lookup_bond = lookup_bond, .commit_bond = commit_bond, .forget_bond = forget_bond, .bond_at = bond_at
    };
    if (q9_bt_init(&worker->service, input, &backend)) return -1;
    return q9_bt_restore(&worker->service, now) < 0 ? -1 : 0;
}

int q9_bt_nimble_worker_poll(struct q9_bt_nimble_worker *worker, uint32_t now)
{
    struct q9_bt_service *service = &worker->service;
    while (worker->count && !worker->failed) {
        struct q9_bt_nimble_event event = worker->events[worker->read];
        worker->read = (worker->read + 1) % Q9_BT_NIMBLE_EVENTS;
        --worker->count;
        switch (event.type) {
        case CONNECTED: q9_bt_connected(service, event.session, event.status, now); break;
        case CHALLENGE: q9_bt_challenge(service, event.session, event.kind, event.passkey, now); break;
        case SECURED: q9_bt_secured(service, event.session, &event.identity, event.secured,
                                    event.bonded, event.authenticated, now); break;
        case DISCOVERED: q9_bt_discovered(service, event.session, event.status ? NULL : &event.handles); break;
        case SUBSCRIBED: q9_bt_subscribed(service, event.session, event.status); break;
        case DISCONNECTED: q9_bt_disconnected(service, event.session, now); break;
        case INPUT: q9_bt_notification(service, event.session, event.attr, event.input, event.length, now); break;
        }
    }
    if (!worker->failed) {
        q9_bt_poll(service, now);
        return 0;
    }
    q9_bt_stop(service);
    return -1;
}
