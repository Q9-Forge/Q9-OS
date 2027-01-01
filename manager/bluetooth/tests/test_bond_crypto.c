#include "../bond_wolf.h"
#include "../classic_vault.h"
#include "../nimble_bonds.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

struct disk {
    uint8_t slot[2][Q9_BT_BOND_IMAGE];
    size_t size[2];
};

static struct ble_store_value_sec remote_key, local_key;

static int read_slot(void *context, unsigned slot, uint8_t *out, size_t capacity)
{
    const struct disk *disk = context;
    assert(disk->size[slot] <= capacity);
    memcpy(out, disk->slot[slot], disk->size[slot]);
    return (int)disk->size[slot];
}

static int write_slot(void *context, unsigned slot, const uint8_t *data, size_t size)
{
    struct disk *disk = context;
    assert(size <= sizeof(disk->slot[slot]));
    memcpy(disk->slot[slot], data, size);
    disk->size[slot] = size;
    return 0;
}

static int remove_slot(void *context, unsigned slot)
{
    struct disk *disk = context;
    disk->size[slot] = 0;
    return 0;
}

static int read_sec(const struct ble_store_value_sec *key, const struct ble_store_key_sec *query,
                    struct ble_store_value_sec *out)
{
    if (!key->key_size || key->peer_addr.type != query->peer_addr.type ||
        memcmp(key->peer_addr.val, query->peer_addr.val, sizeof(key->peer_addr.val)))
        return BLE_HS_ENOENT;
    *out = *key;
    return 0;
}

int ble_store_read_peer_sec(const struct ble_store_key_sec *query, struct ble_store_value_sec *out)
{
    return read_sec(&remote_key, query, out);
}

int ble_store_read_our_sec(const struct ble_store_key_sec *query, struct ble_store_value_sec *out)
{
    return read_sec(&local_key, query, out);
}

int ble_store_write_peer_sec(const struct ble_store_value_sec *value)
{
    remote_key = *value;
    return 0;
}

int ble_store_write_our_sec(const struct ble_store_value_sec *value)
{
    local_key = *value;
    return 0;
}

int ble_store_util_delete_peer(const ble_addr_t *peer)
{
    assert(!memcmp(peer->val, remote_key.peer_addr.val, sizeof(peer->val)));
    memset(&remote_key, 0, sizeof(remote_key));
    memset(&local_key, 0, sizeof(local_key));
    return 0;
}

static int load_key(void *context, uint8_t key[32])
{
    if (!context) {
        memset(key, 0xff, 32);
        return -1;
    }
    memcpy(key, context, 32);
    return 0;
}

static int64_t unavailable_usb(void *context, uint64_t operation, uintptr_t a, uintptr_t b)
{
    (void)operation; (void)a; (void)b;
    ++*(unsigned *)context;
    return -1;
}

static uint32_t empty_enter(void *context) { (void)context; return 0; }
static void empty_leave(void *context, uint32_t state) { (void)context; (void)state; }
static uint32_t time_now(void *context) { (void)context; return 1; }

static void test_classic_vault(const struct q9_bt_bond_io *io, WC_RNG *rng, const uint8_t *key)
{
    static struct q9_bt_classic_runtime runtime;
    static struct q9_hid_input input;
    unsigned usb_calls = 0;
    struct q9_bt_wolf_key_session session = {.load = load_key, .provider = {.rng = rng}};
    const struct q9_bt_classic_runtime_config config = {
        .usb = {&usb_calls, unavailable_usb}, .input = &input, .journal = *io,
        .enter = empty_enter, .leave = empty_leave, .millis = time_now
    };
    assert(!q9_bt_classic_vault_init(&runtime, &session, &config));
    assert(!q9_bt_classic_runtime_control(&runtime, Q9_BT_DEVICE_ACQUIRE, Q9_BT_WORKER_PROTOCOL));
    q9_bt_classic_runtime_host_step(&runtime);
    q9_bt_classic_runtime_usb_step(&runtime);
    assert(q9_bt_classic_runtime_control(&runtime, Q9_BT_DEVICE_POLL, 0) < 0 && !usb_calls);
    assert(!q9_bt_classic_runtime_control(&runtime, Q9_BT_DEVICE_RELEASE, 0));
    q9_bt_classic_runtime_host_step(&runtime);
    session.context = (void *)key;
    assert(!q9_bt_classic_runtime_control(&runtime, Q9_BT_DEVICE_ACQUIRE, Q9_BT_WORKER_PROTOCOL));
    q9_bt_classic_runtime_host_step(&runtime);
    assert(session.active && runtime.device.runtime.bonds.count == 1);
    assert(q9_bt_classic_runtime_control(&runtime, Q9_BT_DEVICE_POLL, 0) == Q9_BT_DEVICE_IDLE);
    q9_bt_classic_runtime_usb_step(&runtime);
    assert(usb_calls == 1);
    q9_bt_classic_runtime_host_step(&runtime);
    assert(!session.active && q9_bt_classic_runtime_control(&runtime, Q9_BT_DEVICE_POLL, 0) < 0);
    for (unsigned i = 0; i < sizeof(session.key); ++i) assert(!session.key[i]);
}

int main(void)
{
    const struct q9_bt_identity id = {1, {1, 2, 3, 4, 5, 0xc6}};
    const uint8_t key[32] = {0x99}, wrong_key[32] = {0x66};
    WC_RNG rng;
    assert(!wc_InitRng(&rng));
    struct q9_bt_bond_wolf provider = {key, &rng};
    struct q9_bt_bond_crypto crypto;
    assert(!q9_bt_bond_wolf_crypto(&crypto, &provider));
    struct disk disk = {0};
    const struct q9_bt_bond_io io = {&disk, read_slot, write_slot, remove_slot};
    struct q9_bt_bonds store;
    assert(!q9_bt_bonds_open(&store, &io, &crypto));

    remote_key = (struct ble_store_value_sec){
        .peer_addr = {1, {1, 2, 3, 4, 5, 0xc6}},
        .key_size = 16, .ltk_present = 1, .irk_present = 1, .authenticated = 1,
        .sc = 1, .ediv = 0x1234, .rand_num = UINT64_C(0xfe00123456789abc)
    };
    memset(remote_key.ltk, 0xab, sizeof(remote_key.ltk));
    memset(remote_key.irk, 0x76, sizeof(remote_key.irk));
    local_key = remote_key;
    local_key.ltk[0] = 0x21;
    const struct ble_store_value_sec expected = remote_key;
    assert(q9_bt_nimble_save_bond(&store, &id, 0));
    assert(!q9_bt_nimble_save_bond(&store, &id, 1));
    assert(!q9_bt_nimble_save_bond(&store, &id, 1));
    assert(memcmp(disk.slot[0], disk.slot[1], 12));
    for (size_t i = 0; i + sizeof(expected.ltk) <= disk.size[0]; ++i)
        assert(memcmp(disk.slot[0] + i, expected.ltk, sizeof(expected.ltk)));

    disk.slot[store.slot][disk.size[store.slot] - 1] ^= 1;
    q9_bt_bonds_close(&store);
    provider.key = wrong_key;
    assert(q9_bt_bonds_open(&store, &io, &crypto));
    provider.key = key;
    assert(!q9_bt_bonds_open(&store, &io, &crypto));
    assert(store.generation == 1);
    assert(!ble_store_util_delete_peer(&expected.peer_addr));
    assert(!q9_bt_nimble_load_bonds(&store));
    assert(remote_key.authenticated && remote_key.sc && remote_key.ltk_present && remote_key.irk_present);
    assert(remote_key.ediv == expected.ediv && remote_key.rand_num == expected.rand_num);
    assert(!memcmp(remote_key.ltk, expected.ltk, sizeof(expected.ltk)));
    assert(!memcmp(remote_key.irk, expected.irk, sizeof(expected.irk)));
    assert(local_key.ltk[0] == 0x21);
    assert(!q9_bt_nimble_forget_bond(&store, &id));
    q9_bt_bonds_close(&store);
    assert(!q9_bt_bonds_open(&store, &io, &crypto));
    assert(!store.count && !remote_key.key_size && !local_key.key_size);
    q9_bt_bonds_close(&store);
    struct q9_bt_bond_vault vault;
    assert(q9_bt_bond_vault_open(&vault, &io, &rng, load_key, NULL));
    for (unsigned i = 0; i < sizeof(vault.session.key); ++i) assert(vault.session.key[i] == 0);
    assert(q9_bt_bond_vault_open(&vault, &io, &rng, load_key, (void *)wrong_key));
    assert(!q9_bt_bond_vault_open(&vault, &io, &rng, load_key, (void *)key));
    assert(!vault.store.count);
    q9_bt_bond_vault_close(&vault);
    for (unsigned i = 0; i < sizeof(vault.session.key); ++i) assert(vault.session.key[i] == 0);
    struct q9_bt_wolf_key_session session = {
        .load = load_key, .context = (void *)key, .provider = {.rng = &rng}
    };
    assert(!q9_bt_wolf_key_open(&session, &crypto));
    assert(q9_bt_wolf_key_open(&session, &crypto));
    q9_bt_wolf_key_close(&session);
    uint8_t sealed[Q9_BT_BOND_IMAGE];
    assert(crypto.seal(crypto.context, key, sizeof(key), sealed, sizeof(sealed)) < 0);
    assert(!q9_bt_wolf_key_open(&session, &crypto));
    assert(crypto.seal(crypto.context, key, sizeof(key), sealed, sizeof(sealed)) > 0);
    struct disk classic_disk = {0};
    const struct q9_bt_bond_io classic_io = {&classic_disk, read_slot, write_slot, remove_slot};
    const struct q9_bt_bond classic = {
        .identity = {Q9_BT_ID_CLASSIC, {1, 2, 3, 4, 5, 6}}, .authenticated = 1,
        .length = 18, .data = {1, 0, 4, 2, 7, 8, 1, 9, 6, 5, 3, 0, 5, 7, 8, 9, 2, 8}
    };
    assert(!q9_bt_bonds_open(&store, &classic_io, &crypto));
    assert(!q9_bt_bonds_put(&store, &classic));
    for (size_t i = 0; i + 16 <= classic_disk.size[store.slot]; ++i)
        assert(memcmp(classic_disk.slot[store.slot] + i, classic.data + 2, 16));
    q9_bt_bonds_close(&store);
    q9_bt_wolf_key_close(&session);
    session.context = (void *)wrong_key;
    assert(!q9_bt_wolf_key_open(&session, &crypto));
    assert(q9_bt_bonds_open(&store, &classic_io, &crypto));
    q9_bt_wolf_key_close(&session);
    session.context = (void *)key;
    assert(!q9_bt_wolf_key_open(&session, &crypto));
    assert(!q9_bt_bonds_open(&store, &classic_io, &crypto));
    const struct q9_bt_bond *loaded = q9_bt_bonds_find(&store, &classic.identity);
    assert(loaded && loaded->length == classic.length && !memcmp(loaded->data, classic.data, classic.length));
    assert(q9_bt_nimble_load_bonds(&store));
    q9_bt_bonds_close(&store);
    q9_bt_wolf_key_close(&session);
    test_classic_vault(&classic_io, &rng, key);
    wc_FreeRng(&rng);
    puts("PASS encrypted NimBLE bond save, recovery, reload and forget");
    puts("PASS encrypted Classic link-key journal, wrong-key rejection and reload");
    puts("PASS Classic runtime leaves USB idle without a protected key and clears its key on failure");
}
