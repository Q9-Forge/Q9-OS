#include "nimble_bonds.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include <string.h>

enum {
    LTK = 1, IRK = 2, CSRK = 4, AUTHENTICATED = 8, SECURE_CONNECTIONS = 16,
    KEY_BYTES = 60, RECORD_BYTES = 2 + 2 * KEY_BYTES, FORMAT = 1
};

static ble_addr_t peer_address(const struct q9_bt_identity *id)
{
    ble_addr_t result = {.type = id->type};
    memcpy(result.val, id->address, sizeof(result.val));
    return result;
}

static void wipe(void *data, size_t size)
{
    volatile uint8_t *p = data;
    while (size--) *p++ = 0;
}

static void encode(uint8_t *out, const struct ble_store_value_sec *value)
{
    out[0] = (value->ltk_present ? LTK : 0) | (value->irk_present ? IRK : 0) |
             (value->csrk_present ? CSRK : 0) | (value->authenticated ? AUTHENTICATED : 0) |
             (value->sc ? SECURE_CONNECTIONS : 0);
    out[1] = value->key_size;
    out[2] = (uint8_t)value->ediv;
    out[3] = (uint8_t)(value->ediv >> 8);
    for (unsigned i = 0; i < 8; ++i) out[4 + i] = (uint8_t)(value->rand_num >> (8 * i));
    if (value->ltk_present) memcpy(out + 12, value->ltk, sizeof(value->ltk));
    if (value->irk_present) memcpy(out + 28, value->irk, sizeof(value->irk));
    if (value->csrk_present) memcpy(out + 44, value->csrk, sizeof(value->csrk));
}

static int decode(struct ble_store_value_sec *value, const uint8_t *in, ble_addr_t peer)
{
    if ((in[0] & ~31) || in[1] > 16 || ((in[0] & LTK) && in[1] < 7)) return -1;
    *value = (struct ble_store_value_sec){
        .peer_addr = peer, .key_size = in[1], .ediv = in[2] | (in[3] << 8),
        .ltk_present = !!(in[0] & LTK), .irk_present = !!(in[0] & IRK),
        .csrk_present = !!(in[0] & CSRK), .authenticated = !!(in[0] & AUTHENTICATED),
        .sc = !!(in[0] & SECURE_CONNECTIONS)
    };
    for (unsigned i = 0; i < 8; ++i) value->rand_num |= (uint64_t)in[4 + i] << (8 * i);
    if (value->ltk_present) memcpy(value->ltk, in + 12, sizeof(value->ltk));
    if (value->irk_present) memcpy(value->irk, in + 28, sizeof(value->irk));
    if (value->csrk_present) memcpy(value->csrk, in + 44, sizeof(value->csrk));
    return 0;
}

int q9_bt_nimble_save_bond(struct q9_bt_bonds *store, const struct q9_bt_identity *id,
                          int authenticated)
{
    if (id->type > 1 || (authenticated != 0 && authenticated != 1)) return -1;
    struct q9_bt_bond entry = {
        .identity = *id, .authenticated = authenticated, .length = RECORD_BYTES, .data = {FORMAT}
    };
    struct ble_store_key_sec key = {.peer_addr = peer_address(id)};
    struct ble_store_value_sec value = {0};
    int status = ble_store_read_peer_sec(&key, &value);
    if (status || !value.ltk_present || value.key_size < 7 || value.key_size > 16 ||
        value.authenticated != authenticated) goto fail;
    encode(entry.data + 2, &value);
    wipe(&value, sizeof(value));
    status = ble_store_read_our_sec(&key, &value);
    if (!status) {
        entry.data[1] = 1;
        encode(entry.data + 2 + KEY_BYTES, &value);
    } else if (status != BLE_HS_ENOENT) {
        goto fail;
    }
    status = q9_bt_bonds_put(store, &entry);
    wipe(&entry, sizeof(entry));
    wipe(&value, sizeof(value));
    return status;

fail:
    wipe(&entry, sizeof(entry));
    wipe(&value, sizeof(value));
    return -1;
}

static int restore(const struct q9_bt_bond *entry)
{
    ble_addr_t addr = peer_address(&entry->identity);
    struct ble_store_value_sec peer = {0}, local = {0};
    int status = -1;
    if (entry->length == RECORD_BYTES && entry->data[0] == FORMAT && entry->data[1] <= 1 &&
        !decode(&peer, entry->data + 2, addr) && peer.ltk_present &&
        peer.authenticated == entry->authenticated &&
        (!entry->data[1] || !decode(&local, entry->data + 2 + KEY_BYTES, addr))) {
        status = ble_store_write_peer_sec(&peer);
        if (!status && entry->data[1]) status = ble_store_write_our_sec(&local);
        if (status) ble_store_util_delete_peer(&addr);
    }
    wipe(&peer, sizeof(peer));
    wipe(&local, sizeof(local));
    return status ? -1 : 0;
}

int q9_bt_nimble_load_bonds(const struct q9_bt_bonds *store)
{
    for (unsigned index = 0; index < store->count; ++index)
        if (store->entries[index].identity.type > 1) return -1;
    unsigned index = 0;
    while (index < store->count) {
        if (restore(&store->entries[index])) {
            while (index) {
                ble_addr_t addr = peer_address(&store->entries[--index].identity);
                ble_store_util_delete_peer(&addr);
            }
            return -1;
        }
        ++index;
    }
    return 0;
}

int q9_bt_nimble_forget_bond(struct q9_bt_bonds *store, const struct q9_bt_identity *id)
{
    int disk = q9_bt_bonds_forget(store, id);
    ble_addr_t addr = peer_address(id);
    int host = ble_store_util_delete_peer(&addr);
    return disk || (host && host != BLE_HS_ENOENT) ? -1 : 0;
}
