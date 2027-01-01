#include "../classic_hci.h"
#include "bond_fixture.h"
#include "native_test.h"

static const struct q9_bt_identity keyboard = {Q9_BT_ID_CLASSIC, {3, 1, 4, 1, 5, 9}};
static const struct q9_bt_identity mouse = {Q9_BT_ID_CLASSIC, {2, 6, 5, 3, 5, 8}};
static const struct q9_bt_classic_key fixture_key = {.type = 0, .value = {2, 7, 1, 8}};
static const uint8_t report[] = {0xa1, Q9_BT_CLASSIC_KEYBOARD, 0, 0, 4, 0, 0, 0, 0, 0, 0xff};

struct fake_radio {
    uint8_t command[26], acl[31];
    size_t command_size, acl_size;
    uint8_t mouse_report[4];
};

static void copy(uint8_t *out, const uint8_t *in, size_t size)
{
    while (size--) *out++ = *in++;
}

static int equal(const uint8_t *a, const uint8_t *b, size_t size)
{
    while (size--) if (*a++ != *b++) return 0;
    return 1;
}

static uint16_t le16(const uint8_t *data)
{
    return data[0] | (uint16_t)data[1] << 8;
}

static int command_out(void *context, const uint8_t *packet, size_t size)
{
    struct fake_radio *radio = context;
    assert(size <= sizeof(radio->command));
    copy(radio->command, packet, size);
    radio->command_size = size;
    return 0;
}

static int acl_out(void *context, const uint8_t *packet, size_t size)
{
    struct fake_radio *radio = context;
    assert(size <= sizeof(radio->acl));
    copy(radio->acl, packet, size);
    radio->acl_size = size;
    return 0;
}

static int choose_pin(void *context, uint32_t *pin)
{
    (void)context;
    *pin = 123456;
    return 0;
}

static int mouse_out(void *context, const uint8_t data[4])
{
    struct fake_radio *radio = context;
    copy(radio->mouse_report, data, 4);
    return 0;
}

static void event(struct q9_classic_hci *host, uint8_t code, const uint8_t *data, unsigned length)
{
    uint8_t packet[25] = {code, (uint8_t)length};
    assert(length <= sizeof(packet) - 2);
    copy(packet + 2, data, length);
    q9_classic_hci_event(host, packet, length + 2, 1);
}

static void acl_on(struct q9_classic_hci *host, uint8_t handle, uint8_t cid,
                   const uint8_t *data, unsigned length)
{
    uint8_t packet[31] = {handle, 0x20, (uint8_t)(length + 4), 0, (uint8_t)length, 0, cid, 0};
    assert(length <= sizeof(packet) - 8);
    copy(packet + 8, data, length);
    q9_classic_hci_acl(host, packet, length + 8, 1);
}

static void acl(struct q9_classic_hci *host, uint8_t cid, const uint8_t *data, unsigned length)
{
    acl_on(host, 0x42, cid, data, length);
}

static void channel(struct q9_classic_hci *host, struct fake_radio *radio, uint8_t local,
                    uint8_t remote, uint8_t psm)
{
    assert(radio->acl_size == 16 && radio->acl[8] == 2 &&
           le16(radio->acl + 12) == psm && le16(radio->acl + 14) == local);
    uint8_t handle = radio->acl[0];
    uint8_t connected[] = {3, radio->acl[9], 8, 0, remote, 0, local, 0, 0, 0, 0, 0};
    acl_on(host, handle, 1, connected, sizeof(connected));
    assert(radio->acl[8] == 4 && le16(radio->acl + 12) == remote);
    uint8_t configured[] = {5, radio->acl[9], 6, 0, local, 0, 0, 0, 0, 0};
    const uint8_t configure[] = {4, 77, 4, 0, local, 0, 0, 0};
    acl_on(host, handle, 1, configure, sizeof(configure));
    assert(radio->acl[8] == 5 && radio->acl[9] == 77 && le16(radio->acl + 12) == remote);
    acl_on(host, handle, 1, configured, sizeof(configured));
}

static void exercise_mouse(struct q9_classic_hci *hci, struct q9_bt_classic *classic,
                           struct fake_radio *radio, int reconnect)
{
    if (reconnect) q9_bt_poll(&classic->service, 1001);
    else {
        assert(!q9_classic_hci_inquire(hci));
        uint8_t found[15] = {1};
        copy(found + 1, mouse.address, 6);
        found[7] = 1;
        found[10] = 0x80;
        found[11] = 5;
        event(hci, 2, found, sizeof(found));
        event(hci, 1, (const uint8_t[]){0}, 1);
        struct q9_bt_identity selected;
        unsigned devices;
        assert(q9_classic_hci_peripheral(hci, 0, &selected, &devices) == 1);
        assert(devices == Q9_BT_CLASSIC_MOUSE);
        assert(!q9_bt_pair(&classic->service, &selected, 0));
    }
    assert(le16(radio->command) == 0x0405);
    assert(equal(radio->command + 3, mouse.address, 6));
    assert(hci->links[0].has_handle && hci->links[1].session);
    uint8_t connection[11] = {0, 0x43, 0, 0, 0, 0, 0, 0, 0, 1, 0};
    copy(connection + 3, mouse.address, 6);
    event(hci, 3, connection, sizeof(connection));
    assert(le16(radio->command) == 0x0411 && radio->command[3] == 0x43);
    event(hci, 0x17, mouse.address, sizeof(mouse.address));
    assert(le16(radio->command) == (reconnect ? 0x040b : 0x040c));
    if (!reconnect) {
        event(hci, 0x16, mouse.address, sizeof(mouse.address));
        assert(!q9_bt_reply(&classic->service, hci->links[1].session, 1, 0));
        assert(le16(radio->command) == 0x040d && radio->command[9] == 4);
        assert(equal(radio->command + 10, (const uint8_t *)"0000", 4));
    }
    const uint8_t movement[] = {0xa1, Q9_BT_CLASSIC_MOUSE, 1, 5, 0xfd, 2};
    acl_on(hci, 0x43, 0x41, movement, sizeof(movement));
    assert(!radio->mouse_report[0]);
    event(hci, 6, (const uint8_t[]){0, 0x43, 0}, 3);
    if (!reconnect) {
        uint8_t key_notice[23] = {0};
        copy(key_notice, mouse.address, 6);
        copy(key_notice + 6, fixture_key.value, sizeof(fixture_key.value));
        event(hci, 0x18, key_notice, sizeof(key_notice));
    }
    event(hci, 8, (const uint8_t[]){0, 0x43, 0, 1}, 4);
    assert(radio->acl[0] == 0x43);
    channel(hci, radio, 0x40, 0x58, 0x11);
    acl_on(hci, 0x43, 0x40, (const uint8_t[]){0}, 1);
    channel(hci, radio, 0x41, 0x59, 0x13);
    acl_on(hci, 0x43, 0x41, movement, sizeof(movement));
    assert(equal(radio->mouse_report, movement + 2, 4));
    assert(hci->links[0].handle == 0x42 && hci->links[1].handle == 0x43);
    event(hci, 5, (const uint8_t[]){0, 0x43, 0, 0x13}, 4);
    const uint8_t second_key[] = {0xa1, Q9_BT_CLASSIC_KEYBOARD, 0, 0, 5, 0, 0, 0, 0, 0};
    acl(hci, 0x41, second_key, sizeof(second_key));
    assert(q9_hid_getchar(classic->service.input) == 'b');
}

static void exercise(struct q9_bt_bonds *store, int reconnect, int fail_save)
{
    static struct q9_bt_classic classic;
    static struct q9_hid_input input;
    static struct q9_classic_hci hci;
    input = (struct q9_hid_input){0};
    struct fake_radio radio = {0};
    const struct q9_classic_hci_transport transport = {
        .context = &radio, .command = command_out, .acl = acl_out, .random_pin = choose_pin,
        .mouse = mouse_out
    };
    struct q9_bt_classic_host host;
    assert(!q9_classic_hci_init(&hci, &classic, &transport, &host));
    assert(!q9_bt_classic_init(&classic, &input, store, &host));
    assert(!q9_classic_hci_start(&hci) && le16(radio.command) == 0x0c03);
    event(&hci, 0x0e, (const uint8_t[]){1, 3, 12, 0}, 4);
    assert(q9_classic_hci_ready(&hci) == 1);
    if (reconnect) assert(q9_bt_restore(&classic.service, 0) == 1 && store->count == 2);
    else {
        assert(!q9_classic_hci_inquire(&hci) && le16(radio.command) == 0x0401);
        uint8_t found[15] = {1};
        copy(found + 1, keyboard.address, sizeof(keyboard.address));
        found[7] = 1;
        found[10] = 0x40;
        found[11] = 5;
        found[13] = 0x34;
        found[14] = 0x12;
        struct q9_bt_identity selected;
        event(&hci, 2, found, sizeof(found));
        assert(q9_classic_hci_keyboard(&hci, 0, &selected) < 0);
        event(&hci, 1, (const uint8_t[]){0}, 1);
        assert(q9_classic_hci_keyboard(&hci, 0, &selected) == 1);
        assert(!q9_bt_pair(&classic.service, &selected, 0));
        assert(le16(radio.command + 13) == 0x9234);
    }
    assert(le16(radio.command) == 0x0405 && radio.command_size == 16);
    if (reconnect) {
        event(&hci, 0x17, keyboard.address, sizeof(keyboard.address));
        assert(le16(radio.command) == 0x040b);
    }
    uint32_t session = hci.links[0].session;
    uint8_t connection[11] = {0, 0x42, 0, 0, 0, 0, 0, 0, 0, 1, 0};
    copy(connection + 3, keyboard.address, sizeof(keyboard.address));
    event(&hci, 3, connection, sizeof(connection));
    assert(le16(radio.command) == 0x0411);
    acl(&hci, 0x41, report, sizeof(report));
    assert(q9_hid_getchar(&input) < 0);
    event(&hci, 0x17, keyboard.address, sizeof(keyboard.address));
    if (reconnect) {
        assert(le16(radio.command) == 0x040b && radio.command_size == 25);
        for (unsigned i = 0; i < sizeof(fixture_key.value); ++i)
            assert(radio.command[i + 9] == fixture_key.value[i]);
    } else {
        assert(le16(radio.command) == 0x040c);
        event(&hci, 0x16, keyboard.address, sizeof(keyboard.address));
        enum q9_bt_pair_kind kind;
        uint32_t pin;
        assert(q9_bt_pending(&classic.service, session, &kind, &pin) &&
               kind == Q9_BT_DISPLAY_PASSKEY && pin == 123456);
        assert(!q9_bt_reply(&classic.service, session, 1, pin));
        assert(le16(radio.command) == 0x040d && radio.command[9] == 6);
        for (unsigned i = 0; i < 6; ++i) assert(radio.command[i + 10] == (uint8_t)('1' + i));
    }
    event(&hci, 6, (const uint8_t[]){0, 0x42, 0}, 3);
    assert(le16(radio.command) == 0x0413);
    uint32_t generation = store->generation;
    event(&hci, 8, (const uint8_t[]){0, 0x42, 0, 1}, 4);
    if (!reconnect) {
        assert(!radio.acl_size);
        uint8_t key_notice[23] = {0};
        copy(key_notice, keyboard.address, sizeof(keyboard.address));
        copy(key_notice + 6, fixture_key.value, sizeof(fixture_key.value));
        event(&hci, 0x18, key_notice, sizeof(key_notice));
    }
    assert(store->generation == generation);
    channel(&hci, &radio, 0x40, 0x54, 0x11);
    assert(radio.acl_size == 9 && le16(radio.acl + 6) == 0x54 && radio.acl[8] == 0x70);
    acl(&hci, 0x40, (const uint8_t[]){0}, 1);
    channel(&hci, &radio, 0x41, 0x55, 0x13);
    acl(&hci, 0x41, report, sizeof(report));
    if (fail_save) {
        assert(store->generation == generation && !store->count && le16(radio.command) == 0x0406);
        assert(q9_hid_getchar(&input) < 0);
    } else {
        assert(store->generation == generation + !reconnect && store->count == (reconnect ? 2 : 1));
        assert(q9_hid_getchar(&input) == 'a');
        const uint8_t release[] = {0xa1, Q9_BT_CLASSIC_KEYBOARD, 0, 0, 0, 0, 0, 0, 0, 0};
        acl(&hci, 0x41, release, sizeof(release));
        exercise_mouse(&hci, &classic, &radio, reconnect);
        assert(store->count == 2);
        event(&hci, 8, (const uint8_t[]){0, 0x42, 0, 0}, 4);
        acl(&hci, 0x41, report, sizeof(report));
        assert(q9_hid_getchar(&input) < 0 && le16(radio.command) == 0x0406);
    }
    event(&hci, 5, (const uint8_t[]){0, 0x42, 0, 0x13}, 4);
    q9_bt_classic_stop(&classic);
    q9_classic_hci_stop(&hci);
}

#ifdef Q9_BT_TEST_NATIVE
#include "../bond_files.h"

Q9_TEST_PROGRAM
{
    while (*args == ' ') ++args;
    assert(*args == 'w' || *args == 'r');
    int reconnect = *args == 'r';
    static struct q9_bt_bonds store;
    struct q9_bt_bond_files files = {{"/dd/SYS/btclassic.0", "/dd/SYS/btclassic.1"}};
    struct q9_bt_bond_io io;
    q9_bt_bond_files_io(&io, &files);
    const struct q9_bt_bond_crypto crypto = {NULL, fixture_seal, fixture_unseal};
    assert(!q9_bt_bonds_open(&store, &io, &crypto) && !!store.count == reconnect);
    exercise(&store, reconnect, 0);
    q9_bt_bonds_close(&store);
    Q9_TEST_LOG(reconnect ? "PASS Classic keyboard restored a saved link key after reboot" :
                            "PASS Classic keyboard paired and saved a link key");
    Q9_TEST_LOG(reconnect ? "PASS Classic mouse and keyboard restored simultaneously" :
                            "PASS Classic mouse paired alongside the keyboard");
    return 0;
}
#else
struct memory {
    uint8_t data[2][Q9_BT_BOND_IMAGE];
    size_t length[2];
    int fail;
};

static int read_slot(void *context, unsigned slot, uint8_t *out, size_t capacity)
{
    struct memory *memory = context;
    size_t size = memory->length[slot];
    assert(capacity >= size);
    for (size_t i = 0; i < size; ++i) out[i] = memory->data[slot][i];
    return (int)size;
}

static int write_slot(void *context, unsigned slot, const uint8_t *data, size_t size)
{
    struct memory *memory = context;
    if (memory->fail) return -1;
    assert(size <= sizeof(memory->data[slot]));
    for (size_t i = 0; i < size; ++i) memory->data[slot][i] = data[i];
    memory->length[slot] = size;
    return 0;
}

static int remove_slot(void *context, unsigned slot)
{
    struct memory *memory = context;
    memory->length[slot] = 0;
    return 0;
}

Q9_TEST_PROGRAM
{
    static struct q9_bt_bonds store;
    struct memory disk = {.fail = 1};
    const struct q9_bt_bond_io io = {&disk, read_slot, write_slot, remove_slot};
    const struct q9_bt_bond_crypto crypto = {NULL, fixture_seal, fixture_unseal};
    assert(!q9_bt_bonds_open(&store, &io, &crypto));
    exercise(&store, 0, 1);
    disk.fail = 0;
    exercise(&store, 0, 0);
    q9_bt_bonds_close(&store);
    assert(!q9_bt_bonds_open(&store, &io, &crypto));
    exercise(&store, 1, 0);
    q9_bt_bonds_close(&store);
    Q9_TEST_LOG("PASS Classic pairing, link-key persistence, reconnect, and input blocked on save failure");
    return 0;
}
#endif
