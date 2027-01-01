#include "classic.h"

enum { KEY_FORMAT = 1, KEY_RECORD_SIZE = 2 + Q9_BT_CLASSIC_KEY_SIZE };

static int valid_devices(unsigned devices)
{
    return devices && !(devices & ~(Q9_BT_CLASSIC_KEYBOARD | Q9_BT_CLASSIC_MOUSE));
}

static void wipe(void *memory, size_t size)
{
    volatile uint8_t *bytes = memory;
    while (size--) *bytes++ = 0;
}

static int supported_key(uint8_t type)
{
    /* Legacy combination key or an authenticated SSP combination key. */
    return type == 0 || type == 5 || type == 8;
}

static int valid_bond(const struct q9_bt_bond *bond)
{
    return bond->identity.type == Q9_BT_ID_CLASSIC && bond->authenticated == 1 &&
        (bond->length == KEY_RECORD_SIZE ||
         (bond->length == KEY_RECORD_SIZE + 1 && valid_devices(bond->data[KEY_RECORD_SIZE]))) &&
        bond->data[0] == KEY_FORMAT && supported_key(bond->data[1]);
}

int q9_bt_classic_saved_key(const struct q9_bt_classic *classic, const struct q9_bt_identity *identity,
                           struct q9_bt_classic_key *key)
{
    const struct q9_bt_bond *bond = q9_bt_bonds_find(classic->store, identity);
    if (!bond || !valid_bond(bond)) return -1;
    *key = (struct q9_bt_classic_key){.type = bond->data[1],
        .devices = bond->length == KEY_RECORD_SIZE ? Q9_BT_CLASSIC_KEYBOARD : bond->data[KEY_RECORD_SIZE]};
    for (unsigned i = 0; i < sizeof(key->value); ++i) key->value[i] = bond->data[i + 2];
    return 0;
}

static struct q9_bt_classic_link *find_link(struct q9_bt_classic *classic, uint32_t session)
{
    if (session)
        for (unsigned i = 0; i < Q9_BT_PEERS; ++i)
            if (classic->links[i].session == session) return &classic->links[i];
    return NULL;
}

static int connect(void *context, uint32_t session, const struct q9_bt_identity *identity)
{
    struct q9_bt_classic *classic = context;
    if (identity->type != Q9_BT_ID_CLASSIC) return -1;
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i) {
        struct q9_bt_classic_link *link = &classic->links[i];
        if (link->session) continue;
        if (classic->host.connect(classic->host.context, session, identity->address)) return -1;
        *link = (struct q9_bt_classic_link){.session = session, .peer = *identity};
        return 0;
    }
    return -1;
}

static int secure(void *context, uint32_t session, int pairing)
{
    struct q9_bt_classic *classic = context;
    struct q9_bt_classic_link *link = find_link(classic, session);
    if (!link) return -1;
    link->pairing = pairing;
    link->securing = 1;
    if (pairing) return classic->host.secure(classic->host.context, session, NULL);
    struct q9_bt_classic_key key;
    if (q9_bt_classic_saved_key(classic, &link->peer, &key)) return -1;
    int result = classic->host.secure(classic->host.context, session, &key);
    wipe(&key, sizeof(key));
    return result;
}

static int answer(void *context, uint32_t session, int accept, uint32_t passkey)
{
    struct q9_bt_classic *classic = context;
    return classic->host.answer(classic->host.context, session, accept, passkey);
}

static int discover(void *context, uint32_t session)
{
    struct q9_bt_classic *classic = context;
    return classic->host.open_boot_hid(classic->host.context, session);
}

static void disconnect(void *context, uint32_t session)
{
    struct q9_bt_classic *classic = context;
    struct q9_bt_classic_link *link = find_link(classic, session);
    if (link) wipe(link, sizeof(*link));
    classic->host.disconnect(classic->host.context, session);
}

static int lookup(void *context, const struct q9_bt_identity *identity, int *authenticated)
{
    struct q9_bt_classic *classic = context;
    if (identity->type != Q9_BT_ID_CLASSIC) return -1;
    const struct q9_bt_bond *bond = q9_bt_bonds_find(classic->store, identity);
    if (!bond) return 0;
    if (!valid_bond(bond)) return -1;
    *authenticated = 1;
    return 1;
}

static int commit(void *context, uint32_t session, const struct q9_bt_identity *identity,
                  int authenticated)
{
    struct q9_bt_classic *classic = context;
    struct q9_bt_classic_link *link = find_link(classic, session);
    if (!link || !link->pairing || !link->has_key || !authenticated ||
        q9_bt_bonds_find(classic->store, identity)) return -1;
    struct q9_bt_bond bond = {.identity = *identity, .authenticated = 1,
                             .length = KEY_RECORD_SIZE, .data = {KEY_FORMAT, link->provisional.type}};
    for (unsigned i = 0; i < sizeof(link->provisional.value); ++i)
        bond.data[i + 2] = link->provisional.value[i];
    if (link->provisional.devices && link->provisional.devices != Q9_BT_CLASSIC_KEYBOARD) {
        bond.data[KEY_RECORD_SIZE] = link->provisional.devices;
        ++bond.length;
    }
    int result = q9_bt_bonds_put(classic->store, &bond);
    wipe(&bond, sizeof(bond));
    wipe(&link->provisional, sizeof(link->provisional));
    link->has_key = link->pairing = 0;
    return result;
}

static int forget(void *context, const struct q9_bt_identity *identity)
{
    struct q9_bt_classic *classic = context;
    if (identity->type != Q9_BT_ID_CLASSIC) return -1;
    return q9_bt_bonds_forget(classic->store, identity);
}

static int bond_at(void *context, unsigned index, struct q9_bt_identity *identity)
{
    struct q9_bt_classic *classic = context;
    if (index >= classic->store->count) return 0;
    const struct q9_bt_bond *entry = &classic->store->entries[index];
    if (!valid_bond(entry)) return -1;
    *identity = entry->identity;
    return 1;
}

int q9_bt_classic_init(struct q9_bt_classic *classic, struct q9_hid_input *input,
                       struct q9_bt_bonds *store, const struct q9_bt_classic_host *host)
{
    if (!classic || !input || !store || !store->crypto.seal || !host || !host->connect ||
        !host->secure || !host->answer || !host->open_boot_hid || !host->disconnect) return -1;
    for (unsigned i = 0; i < store->count; ++i)
        if (!valid_bond(&store->entries[i])) return -1;
    *classic = (struct q9_bt_classic){.host = *host, .store = store};
    const struct q9_bt_backend backend = {
        .context = classic, .connect = connect, .secure = secure, .answer = answer,
        .discover_hid = discover, .disconnect = disconnect, .lookup_bond = lookup,
        .commit_bond = commit, .forget_bond = forget, .bond_at = bond_at, .direct_boot_reports = 1
    };
    return q9_bt_init(&classic->service, input, &backend);
}

void q9_bt_classic_stop(struct q9_bt_classic *classic)
{
    q9_bt_stop(&classic->service);
    wipe(classic->links, sizeof(classic->links));
}

void q9_bt_classic_connected(struct q9_bt_classic *classic, uint32_t session, int status, uint32_t now)
{
    struct q9_bt_classic_link *link = find_link(classic, session);
    if (status && link) wipe(link, sizeof(*link));
    q9_bt_connected(&classic->service, session, status, now);
}

void q9_bt_classic_challenge(struct q9_bt_classic *classic, uint32_t session,
                            enum q9_bt_pair_kind kind, uint32_t passkey, uint32_t now)
{
    q9_bt_challenge(&classic->service, session, kind, passkey, now);
}

void q9_bt_classic_secured(struct q9_bt_classic *classic, uint32_t session, const uint8_t address[6],
                          int encrypted, int authenticated, const struct q9_bt_classic_key *key,
                          uint32_t now)
{
    struct q9_bt_classic_link *link = find_link(classic, session);
    if (!link) return;
    struct q9_bt_identity identity = {.type = Q9_BT_ID_CLASSIC};
    if (address)
        for (unsigned i = 0; i < sizeof(identity.address); ++i) identity.address[i] = address[i];
    if (!link->securing) {
        if (!encrypted || !authenticated || key)
            q9_bt_secured(&classic->service, session, NULL, 0, 0, 0, now);
        return;
    }
    link->securing = 0;
    int valid = authenticated && encrypted &&
        (link->pairing ? key && supported_key(key->type) &&
                         (!key->devices || valid_devices(key->devices)) : !key);
    if (valid && link->pairing) {
        link->provisional = *key;
        link->has_key = 1;
    }
    q9_bt_secured(&classic->service, session, address ? &identity : NULL,
                  encrypted, valid, authenticated, now);
}

void q9_bt_classic_hid_ready(struct q9_bt_classic *classic, uint32_t session, unsigned devices)
{
    unsigned supported = Q9_BT_CLASSIC_KEYBOARD | Q9_BT_CLASSIC_MOUSE;
    if (devices & ~supported) devices = 0;
    q9_bt_boot_ready(&classic->service, session, devices & Q9_BT_CLASSIC_KEYBOARD,
                     devices & Q9_BT_CLASSIC_MOUSE);
}

void q9_bt_classic_disconnected(struct q9_bt_classic *classic, uint32_t session, uint32_t now)
{
    struct q9_bt_classic_link *link = find_link(classic, session);
    if (link) wipe(link, sizeof(*link));
    q9_bt_disconnected(&classic->service, session, now);
}

int q9_bt_classic_input(struct q9_bt_classic *classic, uint32_t session,
                        const uint8_t *data, size_t size, uint32_t now)
{
    /* DATA / Input followed by the Classic Bluetooth Boot Report ID. */
    if (!data || size < 2 || data[0] != 0xa1) return -1;
    size_t length;
    switch (data[1]) {
    case Q9_BT_CLASSIC_KEYBOARD: length = Q9_HOG_KEYBOARD_REPORT_BYTES; break;
    case Q9_BT_CLASSIC_MOUSE: length = Q9_HOG_MOUSE_REPORT_BYTES; break;
    default: return 0;
    }
    if (size - 2 < length) return -1;
    /* Optional trailing bytes are vendor or report-protocol data. */
    return q9_bt_notification(&classic->service, session, data[1], data + 2, length, now);
}
