#include "bonds.h"

enum { HEADER = 9, RECORD_HEADER = 9, SNAPSHOT = HEADER + Q9_BT_PEERS * (RECORD_HEADER + Q9_BT_BOND_DATA) };
static const uint8_t magic[] = {'Q','9','B',1};

static void copy(uint8_t *dst, const uint8_t *src, size_t size)
{
    while (size--) *dst++ = *src++;
}

static void wipe(void *memory, size_t size)
{
    volatile uint8_t *bytes = memory;
    while (size--) *bytes++ = 0;
}

static int same(const struct q9_bt_identity *a, const struct q9_bt_identity *b)
{
    if (a->type != b->type) return 0;
    for (unsigned i = 0; i < sizeof(a->address); ++i)
        if (a->address[i] != b->address[i]) return 0;
    return 1;
}

const struct q9_bt_bond *q9_bt_bonds_find(const struct q9_bt_bonds *store,
                                           const struct q9_bt_identity *identity)
{
    for (unsigned i = 0; i < store->count; ++i)
        if (same(&store->entries[i].identity, identity)) return &store->entries[i];
    return NULL;
}

static int decode(struct q9_bt_bonds *store, const uint8_t *bytes, size_t length)
{
    if (length < HEADER || bytes[8] > Q9_BT_PEERS) return -1;
    for (unsigned i = 0; i < sizeof(magic); ++i)
        if (bytes[i] != magic[i]) return -1;
    store->generation = 0;
    for (unsigned i = 0; i < 4; ++i) store->generation |= (uint32_t)bytes[4 + i] << (8 * i);
    if (!store->generation) return -1;
    size_t offset = HEADER;
    for (unsigned i = 0; i < bytes[8]; ++i) {
        if (length - offset < RECORD_HEADER) return -1;
        struct q9_bt_bond *entry = &store->entries[i];
        entry->identity.type = bytes[offset++];
        copy(entry->identity.address, bytes + offset, sizeof(entry->identity.address));
        offset += sizeof(entry->identity.address);
        entry->authenticated = bytes[offset++];
        entry->length = bytes[offset++];
        if (entry->identity.type > Q9_BT_ID_CLASSIC || entry->authenticated > 1 || !entry->length ||
            entry->length > Q9_BT_BOND_DATA || entry->length > length - offset ||
            q9_bt_bonds_find(store, &entry->identity)) return -1;
        copy(entry->data, bytes + offset, entry->length);
        offset += entry->length;
        ++store->count;
    }
    return length == offset ? 0 : -1;
}

/* 1 valid, 0 missing, -1 exists but failed validation, -2 I/O failure. */
static int read_slot(struct q9_bt_bonds *slot, unsigned index)
{
    uint8_t sealed[Q9_BT_BOND_IMAGE], plain[SNAPSHOT];
    int size = slot->io.read(slot->io.context, index, sealed, sizeof(sealed));
    if (size <= 0) return size == Q9_BT_BOND_DAMAGED ? -1 : size ? -2 : 0;
    if ((size_t)size > sizeof(sealed)) return -1;
    int length = slot->crypto.unseal(slot->crypto.context, sealed, (size_t)size, plain, sizeof(plain));
    int ok = length > 0 && (size_t)length <= sizeof(plain) && !decode(slot, plain, (size_t)length);
    wipe(plain, sizeof(plain));
    slot->slot = index;
    return ok ? 1 : -1;
}

int q9_bt_bonds_open(struct q9_bt_bonds *store, const struct q9_bt_bond_io *io,
                     const struct q9_bt_bond_crypto *crypto)
{
    if (!store || !io || !crypto || !io->read || !io->write || !io->remove ||
        !crypto->seal || !crypto->unseal) return -1;
    *store = (struct q9_bt_bonds){.io = *io, .crypto = *crypto};
    struct q9_bt_bonds other = *store;
    int first = read_slot(store, 0), second = read_slot(&other, 1);
    int ok = first != -2 && second != -2 &&
        ((first == 0 && second == 0) || first == 1 || second == 1);
    if (first == 1 && second == 1 && store->generation == other.generation) ok = 0;
    if (second == 1 && (first != 1 || other.generation > store->generation)) *store = other;
    wipe(&other, sizeof(other));
    if (!ok) q9_bt_bonds_close(store);
    return ok ? 0 : -1;
}

static size_t encode(const struct q9_bt_bonds *store, uint8_t *plain)
{
    copy(plain, magic, sizeof(magic));
    for (unsigned i = 0; i < 4; ++i) plain[4 + i] = (uint8_t)(store->generation >> (8 * i));
    plain[8] = (uint8_t)store->count;
    size_t offset = HEADER;
    for (unsigned i = 0; i < store->count; ++i) {
        const struct q9_bt_bond *entry = &store->entries[i];
        plain[offset++] = entry->identity.type;
        copy(plain + offset, entry->identity.address, sizeof(entry->identity.address));
        offset += sizeof(entry->identity.address);
        plain[offset++] = entry->authenticated;
        plain[offset++] = entry->length;
        copy(plain + offset, entry->data, entry->length);
        offset += entry->length;
    }
    return offset;
}

static int publish(struct q9_bt_bonds *store, struct q9_bt_bonds *next, int forget)
{
    if (!store->io.write || store->generation == UINT32_MAX) return -1;
    next->generation = store->generation + 1;
    next->slot = store->slot ^ 1U;
    uint8_t plain[SNAPSHOT], sealed[Q9_BT_BOND_IMAGE], verify[Q9_BT_BOND_IMAGE];
    size_t length = encode(next, plain);
    int size = store->crypto.seal(store->crypto.context, plain, length, sealed, sizeof(sealed));
    wipe(plain, sizeof(plain));
    if (size <= 0 || (size_t)size > sizeof(sealed)) return -1;
    int verified = !store->io.write(store->io.context, next->slot, sealed, (size_t)size) &&
                   store->io.read(store->io.context, next->slot, verify, sizeof(verify)) == size;
    for (int i = 0; verified && i < size; ++i) verified = verify[i] == sealed[i];
    if (!verified) {
        store->io.remove(store->io.context, next->slot);
        return -1;
    }
    unsigned previous = store->slot;
    *store = *next;
    /* A completed forget leaves no older snapshot with the revoked bond. */
    if (forget && store->io.remove(store->io.context, previous)) return -1;
    return 0;
}

int q9_bt_bonds_put(struct q9_bt_bonds *store, const struct q9_bt_bond *entry)
{
    if (!entry || entry->identity.type > Q9_BT_ID_CLASSIC || entry->authenticated > 1 ||
        !entry->length || entry->length > Q9_BT_BOND_DATA) return -1;
    const struct q9_bt_bond *old = q9_bt_bonds_find(store, &entry->identity);
    if (!old && store->count == Q9_BT_PEERS) return -1;
    struct q9_bt_bonds next = *store;
    unsigned index = old ? (unsigned)(old - store->entries) : next.count++;
    next.entries[index] = *entry;
    int result = publish(store, &next, 0);
    wipe(&next, sizeof(next));
    return result;
}

int q9_bt_bonds_forget(struct q9_bt_bonds *store, const struct q9_bt_identity *id)
{
    const struct q9_bt_bond *old = q9_bt_bonds_find(store, id);
    if (!old)
        return store->generation ? store->io.remove(store->io.context, store->slot ^ 1U) : 0;
    struct q9_bt_bonds next = *store;
    unsigned index = (unsigned)(old - store->entries);
    for (unsigned i = index + 1; i < next.count; ++i) next.entries[i - 1] = next.entries[i];
    wipe(&next.entries[--next.count], sizeof(next.entries[0]));
    int result = publish(store, &next, 1);
    wipe(&next, sizeof(next));
    return result;
}

void q9_bt_bonds_close(struct q9_bt_bonds *store)
{
    wipe(store, sizeof(*store));
}
