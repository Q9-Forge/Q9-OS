#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../service.h"

static const struct q9_bt_identity keyboard_id = {0, {1, 2, 3, 4, 5, 6}};
static const struct q9_bt_identity mouse_id = {1, {2, 3, 4, 5, 6, 7}};
static const struct q9_hog_characteristics keyboard = {10, 20, 21, 0, 0};
static const struct q9_hog_characteristics mouse = {30, 0, 0, 40, 41};

struct bond {
    int saved, authenticated;
};

struct controller {
    struct bond bonds[2];
    uint32_t connected, secured, discovered, answered, disconnected, passkey;
    unsigned new_pair, accepts, connects, commits, writes;
    int fail_commit, fail_write, fail_connect;
};

static unsigned index_of(const struct q9_bt_identity *id)
{
    assert(id->address[0] == 1 || id->address[0] == 2);
    return id->address[0] - 1;
}

static int connect_peer(void *context, uint32_t session, const struct q9_bt_identity *id)
{
    struct controller *c = context;
    (void)index_of(id);
    c->connected = session;
    ++c->connects;
    return c->fail_connect;
}

static int secure_peer(void *context, uint32_t session, int fresh)
{
    struct controller *c = context;
    c->secured = session;
    c->new_pair = fresh;
    return 0;
}

static int answer(void *context, uint32_t session, int accept, uint32_t passkey)
{
    struct controller *c = context;
    c->answered = session;
    c->passkey = passkey;
    c->accepts += !!accept;
    return 0;
}

static int discover(void *context, uint32_t session)
{
    struct controller *c = context;
    c->discovered = session;
    return 0;
}

static void disconnect(void *context, uint32_t session)
{
    struct controller *c = context;
    c->disconnected = session;
}

static int write_gatt(void *context, uint32_t session, uint16_t handle,
                      const uint8_t *bytes, size_t size, int response)
{
    struct controller *c = context;
    assert(session == c->discovered);
    if (handle == 10 || handle == 30)
        assert(size == 1 && bytes[0] == 0 && !response);
    else
        assert((handle == 21 || handle == 41) && size == 2 && bytes[0] == 1 &&
               !bytes[1] && response);
    ++c->writes;
    return c->fail_write;
}

static int lookup(void *context, const struct q9_bt_identity *id, int *authenticated)
{
    struct controller *c = context;
    struct bond bond = c->bonds[index_of(id)];
    *authenticated = bond.authenticated;
    return bond.saved;
}

static int commit(void *context, uint32_t session, const struct q9_bt_identity *id, int authenticated)
{
    struct controller *c = context;
    assert(session == c->discovered);
    if (c->fail_commit) return -1;
    c->bonds[index_of(id)] = (struct bond){1, authenticated};
    ++c->commits;
    return 0;
}

static int forget(void *context, const struct q9_bt_identity *id)
{
    struct controller *c = context;
    c->bonds[index_of(id)] = (struct bond){0};
    return 0;
}

static int bond_at(void *context, unsigned index, struct q9_bt_identity *id)
{
    struct controller *c = context;
    const struct q9_bt_identity known[] = {keyboard_id, mouse_id};
    for (unsigned i = 0; i < 2; ++i) {
        if (!c->bonds[i].saved) continue;
        if (!index--) {
            *id = known[i];
            return 1;
        }
    }
    return 0;
}

static void init(struct q9_bt_service *service, struct q9_hid_input *input, struct controller *c)
{
    struct q9_bt_backend host = {
        .context = c, .connect = connect_peer, .secure = secure_peer, .answer = answer,
        .discover_hid = discover, .disconnect = disconnect, .write_gatt = write_gatt,
        .lookup_bond = lookup, .commit_bond = commit, .forget_bond = forget, .bond_at = bond_at
    };
    assert(!q9_bt_init(service, input, &host));
}

static void pair_and_reconnect(void)
{
    static const uint8_t press[8] = {2, 0, 4};
    static const uint8_t move[] = {1, 7, (uint8_t)-3};
    struct controller c = {0};
    struct q9_bt_service service;
    struct q9_hid_input input = {0};
    enum q9_bt_pair_kind kind;
    uint32_t passkey;

    init(&service, &input, &c);
    assert(q9_bt_reconnect(&service, &keyboard_id, 0) < 0);
    assert(!q9_bt_pair(&service, &keyboard_id, 0));
    uint32_t first = c.connected;
    q9_bt_connected(&service, first, 0, 1);
    assert(c.secured == first && c.new_pair);
    assert(q9_bt_notification(&service, first, 20, press, sizeof(press), 2) == 0);
    q9_bt_challenge(&service, first, Q9_BT_DISPLAY_PASSKEY, 4312, 2);
    assert(q9_bt_pending(&service, first, &kind, &passkey));
    assert(kind == Q9_BT_DISPLAY_PASSKEY && passkey == 4312);
    assert(!q9_bt_reply(&service, first, 1, 0));
    assert(c.answered == first && c.passkey == 4312 && c.accepts == 1);
    q9_bt_secured(&service, first, &keyboard_id, 1, 1, 1, 3);
    assert(c.discovered == first && !c.commits);
    assert(q9_bt_notification(&service, first, 20, press, sizeof(press), 4) == 0);
    q9_bt_discovered(&service, first, &keyboard);
    assert(c.bonds[0].saved && c.bonds[0].authenticated && c.commits == 1);
    assert(q9_bt_notification(&service, first, 20, press, sizeof(press), 5) == 1);
    assert(q9_hid_getchar(&input) == 'A');
    assert(q9_bt_pair(&service, &keyboard_id, 6) < 0);
    q9_bt_disconnected(&service, first, 6);
    q9_bt_poll(&service, 1005);
    assert(c.connects == 1 && q9_hid_getchar(&input) == -1);
    q9_bt_poll(&service, 1006);
    uint32_t second = c.connected;
    assert(second != first && c.connects == 2);
    q9_bt_connected(&service, second, 0, 1007);
    assert(!c.new_pair);
    q9_bt_secured(&service, second, &keyboard_id, 1, 1, 1, 1008);
    q9_bt_discovered(&service, second, &keyboard);
    assert(c.commits == 1 && c.accepts == 1);
    assert(q9_bt_notification(&service, first, 20, press, sizeof(press), 1009) == 0);
    assert(q9_bt_notification(&service, second, 20, press, sizeof(press), 1009) == 1);
    assert(q9_hid_getchar(&input) == 'A');

    assert(!q9_bt_pair(&service, &mouse_id, 1010));
    uint32_t pointer = c.connected;
    q9_bt_connected(&service, pointer, 0, 1011);
    q9_bt_challenge(&service, pointer, Q9_BT_JUST_WORKS, 0, 1012);
    assert(q9_bt_pending(&service, pointer, &kind, &passkey));
    assert(kind == Q9_BT_JUST_WORKS);
    assert(!q9_bt_reply(&service, pointer, 1, 0));
    q9_bt_secured(&service, pointer, &mouse_id, 1, 1, 0, 1013);
    q9_bt_discovered(&service, pointer, &mouse);
    assert(c.bonds[1].saved && !c.bonds[1].authenticated && c.commits == 2);
    assert(q9_hid_mouse_event(&input) == (INT64_C(1) << 32));
    assert(q9_bt_notification(&service, pointer, 40, move, sizeof(move), 1014) == 1);
    int64_t event = q9_hid_mouse_event(&input);
    assert((event & 7) == 1 && ((event >> 8) & 255) == 7 && (int8_t)(event >> 16) == -3);
    assert(!q9_bt_forget(&service, &mouse_id) && !c.bonds[1].saved);
    assert(q9_hid_mouse_event(&input) == 0 && c.disconnected == pointer);
    assert(q9_bt_reconnect(&service, &mouse_id, 1015) < 0);
    q9_bt_stop(&service);
    assert(c.disconnected == second);

    /* Recreate the service while preserving the stack's private bond store. */
    init(&service, &input, &c);
    assert(q9_bt_restore(&service, 0) == 1);
    uint32_t boot_session = c.connected;
    q9_bt_connected(&service, boot_session, 0, 1);
    assert(!c.new_pair);
    q9_bt_secured(&service, boot_session, &keyboard_id, 1, 1, 1, 2);
    q9_bt_discovered(&service, boot_session, &keyboard);
    assert(c.commits == 2 && c.accepts == 2);
    assert(q9_bt_notification(&service, boot_session, 20, press, sizeof(press), 3) == 1);
    assert(q9_hid_getchar(&input) == 'A');
    q9_bt_secured(&service, boot_session, &keyboard_id, 0, 1, 1, 4);
    assert(c.disconnected == boot_session);
    assert(q9_bt_notification(&service, boot_session, 20, press, sizeof(press), 5) == 0);
    q9_bt_poll(&service, 5000);
    assert(q9_hid_getchar(&input) == -1);
}

static void reject_or_fail_pairing(void)
{
    struct controller c = {0};
    struct q9_bt_service service;
    struct q9_hid_input input = {0};
    init(&service, &input, &c);
    assert(!q9_bt_pair(&service, &keyboard_id, 0));
    q9_bt_connected(&service, c.connected, 0, 1);
    q9_bt_challenge(&service, c.connected, Q9_BT_ENTER_PASSKEY, 0, 2);
    assert(q9_bt_reply(&service, c.connected, 1, 1000000) < 0 && c.accepts == 0);
    assert(!q9_bt_reply(&service, c.connected, 0, 0) && c.disconnected == c.connected);
    assert(!c.bonds[0].saved);
    assert(!q9_bt_pair(&service, &keyboard_id, 3));
    q9_bt_connected(&service, c.connected, 0, 4);
    q9_bt_secured(&service, c.connected, &keyboard_id, 1, 1, 1, 5);  /* no consent */
    assert(c.disconnected == c.connected && !c.commits);

    assert(!q9_bt_pair(&service, &keyboard_id, 6));
    q9_bt_connected(&service, c.connected, 0, 7);
    q9_bt_challenge(&service, c.connected, Q9_BT_DISPLAY_PASSKEY, 3, 8);
    q9_bt_poll(&service, 60008);
    assert(c.disconnected == c.connected && q9_bt_reply(&service, c.connected, 1, 0) < 0);

    assert(!q9_bt_pair(&service, &keyboard_id, 60009));
    q9_bt_connected(&service, c.connected, 0, 60010);
    q9_bt_challenge(&service, c.connected, Q9_BT_DISPLAY_PASSKEY, 3, 60011);
    assert(!q9_bt_reply(&service, c.connected, 1, 0));
    q9_bt_secured(&service, c.connected, &mouse_id, 1, 1, 1, 60012);
    assert(c.disconnected == c.connected && !c.discovered && !c.commits);

    assert(!q9_bt_pair(&service, &mouse_id, 60013));
    q9_bt_connected(&service, c.connected, 0, 60014);
    q9_bt_challenge(&service, c.connected, Q9_BT_JUST_WORKS, 0, 60015);
    assert(!q9_bt_reply(&service, c.connected, 1, 0));
    q9_bt_secured(&service, c.connected, &mouse_id, 1, 1, 0, 60016);
    c.fail_commit = 1;
    q9_bt_discovered(&service, c.connected, &mouse);
    assert(c.disconnected == c.connected && !c.bonds[1].saved);
    assert(q9_hid_mouse_event(&input) == (INT64_C(1) << 32));
    assert(q9_hid_mouse_event(&input) == 0);
    q9_bt_stop(&service);
}

static void reconnect_policy(void)
{
    struct controller c = {.bonds = {{1, 1}, {0, 0}}};
    struct q9_bt_service service;
    struct q9_hid_input input = {0};
    init(&service, &input, &c);
    assert(!q9_bt_reconnect(&service, &keyboard_id, UINT32_MAX - 500));
    q9_bt_connected(&service, c.connected, 1, UINT32_MAX - 400);
    q9_bt_poll(&service, 598);
    assert(c.connects == 1);
    q9_bt_poll(&service, 599);
    assert(c.connects == 2);
    q9_bt_connected(&service, c.connected, 0, 600);
    q9_bt_secured(&service, c.connected, &keyboard_id, 1, 1, 0, 601);
    assert(c.disconnected == c.connected && !c.discovered);
    q9_bt_poll(&service, 5000);
    assert(c.connects == 2);

    assert(!q9_bt_reconnect(&service, &keyboard_id, 6000));
    q9_bt_connected(&service, c.connected, 0, 6001);
    q9_bt_challenge(&service, c.connected, Q9_BT_JUST_WORKS, 0, 6002);
    assert(c.disconnected == c.connected && !c.accepts);
    assert(c.bonds[0].saved);
    q9_bt_stop(&service);
}

int main(void)
{
    pair_and_reconnect();
    reject_or_fail_pairing();
    reconnect_policy();
    puts("PASS simulated Bluetooth pairing, private bond persistence, secure reconnect, forget and downgrade rejection");
}
