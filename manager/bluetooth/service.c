#include "service.h"

enum { LINK_TIMEOUT = 15000, PAIR_TIMEOUT = 60000, RETRY_MIN = 1000, RETRY_STEPS = 3 };

static int same_identity(const struct q9_bt_identity *a, const struct q9_bt_identity *b)
{
    if (a->type != b->type) return 0;
    for (unsigned i = 0; i < sizeof(a->address); ++i)
        if (a->address[i] != b->address[i]) return 0;
    return 1;
}

static struct q9_bt_peer *by_identity(struct q9_bt_service *service,
                                      const struct q9_bt_identity *identity)
{
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i)
        if (service->peers[i].state && same_identity(&service->peers[i].identity, identity))
            return &service->peers[i];
    return NULL;
}

static const struct q9_bt_peer *by_session(const struct q9_bt_service *service, uint32_t session)
{
    if (!session) return NULL;
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i)
        if (service->peers[i].session == session) return &service->peers[i];
    return NULL;
}

static struct q9_bt_peer *active_peer(struct q9_bt_service *service, uint32_t session)
{
    const struct q9_bt_peer *peer = by_session(service, session);
    return peer ? &service->peers[peer - service->peers] : NULL;
}

static void end_link(struct q9_bt_service *service, struct q9_bt_peer *peer, int cancel)
{
    uint32_t session = peer->session;
    q9_hog_close(&peer->hid, session);
    peer->session = 0;
    peer->awaiting_answer = 0;
    peer->consent = 0;
    peer->passkey = 0;
    if (cancel && session) service->host.disconnect(service->host.context, session);
}

static void retire(struct q9_bt_service *service, struct q9_bt_peer *peer, int cancel)
{
    end_link(service, peer, cancel);
    *peer = (struct q9_bt_peer){0};
}

static void retry_or_retire(struct q9_bt_service *service, struct q9_bt_peer *peer,
                            int cancel, uint32_t now)
{
    if (!peer->remembered || service->last_session == UINT32_MAX) {
        retire(service, peer, cancel);
        return;
    }
    end_link(service, peer, cancel);
    peer->state = Q9_BT_RETRY;
    peer->deadline = now + (RETRY_MIN << peer->retry_shift);
    if (peer->retry_shift < RETRY_STEPS) ++peer->retry_shift;
}

static int start_link(struct q9_bt_service *service, struct q9_bt_peer *peer, uint32_t now)
{
    if (service->last_session == UINT32_MAX) {
        retire(service, peer, 0);
        return -1;
    }
    peer->session = ++service->last_session;
    peer->state = Q9_BT_CONNECTING;
    peer->deadline = now + LINK_TIMEOUT;
    if (!service->host.connect(service->host.context, peer->session, &peer->identity)) return 0;
    retry_or_retire(service, peer, 0, now);
    return -1;
}

int q9_bt_init(struct q9_bt_service *service, struct q9_hid_input *input,
                const struct q9_bt_backend *host)
{
    if (!service || !input || !host || !host->connect || !host->secure || !host->answer ||
        !host->discover_hid || !host->disconnect ||
        (!host->write_gatt && !host->subscribe_hid && !host->direct_boot_reports) ||
        !host->lookup_bond || !host->commit_bond || !host->forget_bond || !host->bond_at) return -1;
    *service = (struct q9_bt_service){.input = input, .host = *host};
    return 0;
}

static int request_link(struct q9_bt_service *service, const struct q9_bt_identity *identity,
                        int reconnect, uint32_t now)
{
    if (!identity || by_identity(service, identity)) return -1;
    int authentication = 0;
    int known = service->host.lookup_bond(service->host.context, identity, &authentication);
    if (known != reconnect) return -1;
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i) {
        struct q9_bt_peer *peer = &service->peers[i];
        if (peer->state) continue;
        peer->identity = *identity;
        peer->remembered = reconnect;
        peer->require_authentication = reconnect && authentication;
        return start_link(service, peer, now);
    }
    return -1;
}

int q9_bt_pair(struct q9_bt_service *service, const struct q9_bt_identity *identity, uint32_t now)
{
    return request_link(service, identity, 0, now);
}

int q9_bt_reconnect(struct q9_bt_service *service, const struct q9_bt_identity *identity, uint32_t now)
{
    return request_link(service, identity, 1, now);
}

int q9_bt_restore(struct q9_bt_service *service, uint32_t now)
{
    int restored = 0;
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i) {
        struct q9_bt_identity identity;
        int result = service->host.bond_at(service->host.context, i, &identity);
        if (result < 0) return result;
        if (!result) break;
        if (!q9_bt_reconnect(service, &identity, now)) ++restored;
    }
    return restored;
}

int q9_bt_forget(struct q9_bt_service *service, const struct q9_bt_identity *identity)
{
    if (!identity) return -1;
    struct q9_bt_identity target = *identity;
    struct q9_bt_peer *peer = by_identity(service, &target);
    if (peer) retire(service, peer, 1);
    return service->host.forget_bond(service->host.context, &target);
}

int q9_bt_pending(const struct q9_bt_service *service, uint32_t session,
                  enum q9_bt_pair_kind *kind, uint32_t *passkey)
{
    const struct q9_bt_peer *peer = by_session(service, session);
    if (!peer || !peer->awaiting_answer || !kind || !passkey) return 0;
    *kind = peer->challenge;
    *passkey = peer->passkey;
    return 1;
}

int q9_bt_reply(struct q9_bt_service *service, uint32_t session, int accept, uint32_t passkey)
{
    struct q9_bt_peer *peer = active_peer(service, session);
    if (!peer || !peer->awaiting_answer) return -1;
    if (accept && peer->challenge == Q9_BT_ENTER_PASSKEY && passkey > 999999) return -1;
    uint32_t code = 0;
    if (accept && peer->challenge == Q9_BT_ENTER_PASSKEY) code = passkey;
    if (accept && peer->challenge == Q9_BT_DISPLAY_PASSKEY) code = peer->passkey;
    int result = service->host.answer(service->host.context, session, !!accept, code);
    if (result || !accept) {
        retire(service, peer, 1);
        return result;
    }
    peer->consent = 1;
    peer->awaiting_answer = 0;
    peer->passkey = 0;
    return 0;
}

void q9_bt_connected(struct q9_bt_service *service, uint32_t session, int status, uint32_t now)
{
    struct q9_bt_peer *peer = active_peer(service, session);
    if (!peer || peer->state != Q9_BT_CONNECTING) return;
    if (status) {
        retry_or_retire(service, peer, 0, now);
        return;
    }
    peer->state = Q9_BT_SECURING;
    peer->deadline = now + PAIR_TIMEOUT;
    if (service->host.secure(service->host.context, session, !peer->remembered))
        retire(service, peer, 1);
}

void q9_bt_challenge(struct q9_bt_service *service, uint32_t session,
                     enum q9_bt_pair_kind kind, uint32_t passkey, uint32_t now)
{
    struct q9_bt_peer *peer = active_peer(service, session);
    if (!peer) return;
    if (peer->state != Q9_BT_SECURING || peer->remembered || peer->awaiting_answer || peer->consent ||
        (unsigned)kind > Q9_BT_COMPARE_NUMBER || passkey > 999999) {
        retire(service, peer, 1);
        return;
    }
    peer->deadline = now + PAIR_TIMEOUT;
    peer->challenge = kind;
    peer->passkey = (kind == Q9_BT_DISPLAY_PASSKEY || kind == Q9_BT_COMPARE_NUMBER) ? passkey : 0;
    peer->require_authentication = kind != Q9_BT_JUST_WORKS;
    peer->awaiting_answer = 1;
}

void q9_bt_secured(struct q9_bt_service *service, uint32_t session, const struct q9_bt_identity *identity,
                   int encrypted, int bonded, int authenticated, uint32_t now)
{
    struct q9_bt_peer *peer = active_peer(service, session);
    if (!peer) return;
    if (!identity || !same_identity(&peer->identity, identity) || !encrypted || !bonded ||
        (peer->require_authentication && !authenticated)) {
        retire(service, peer, 1);
        return;
    }
    if (peer->state != Q9_BT_SECURING) return;
    if (!peer->remembered && !peer->consent) {
        retire(service, peer, 1);
        return;
    }
    peer->require_authentication |= !!authenticated;
    peer->state = Q9_BT_DISCOVERING;
    peer->deadline = now + LINK_TIMEOUT;
    if (service->host.discover_hid(service->host.context, session)) retire(service, peer, 1);
}

static void enable_input(struct q9_bt_service *service, struct q9_bt_peer *peer)
{
    if (!peer->remembered && service->host.commit_bond(service->host.context, peer->session,
                                                       &peer->identity, peer->require_authentication)) {
        retire(service, peer, 1);
        return;
    }
    peer->remembered = 1;
    peer->retry_shift = 0;
    peer->state = Q9_BT_READY;
}

void q9_bt_discovered(struct q9_bt_service *service, uint32_t session,
                       const struct q9_hog_characteristics *handles)
{
    struct q9_bt_peer *peer = active_peer(service, session);
    if (!peer || peer->state != Q9_BT_DISCOVERING) return;
    if (service->host.direct_boot_reports) return;
    if (!q9_hog_handles_valid(handles)) {
        retire(service, peer, 1);
        return;
    }
    if (service->host.subscribe_hid) {
        peer->pending_hid = *handles;
        peer->state = Q9_BT_SUBSCRIBING;
        if (service->host.subscribe_hid(service->host.context, session, handles))
            retire(service, peer, 1);
        return;
    }
    if (q9_hog_configure(&peer->hid, service->input, session, handles,
                         service->host.write_gatt, service->host.context)) {
        retire(service, peer, 1);
        return;
    }
    enable_input(service, peer);
}

void q9_bt_subscribed(struct q9_bt_service *service, uint32_t session, int status)
{
    struct q9_bt_peer *peer = active_peer(service, session);
    if (!peer || peer->state != Q9_BT_SUBSCRIBING) return;
    if (status || q9_hog_open(&peer->hid, service->input, session,
                              peer->pending_hid.keyboard_value, peer->pending_hid.mouse_value)) {
        retire(service, peer, 1);
        return;
    }
    enable_input(service, peer);
}

void q9_bt_boot_ready(struct q9_bt_service *service, uint32_t session,
                      uint16_t keyboard, uint16_t mouse)
{
    struct q9_bt_peer *peer = active_peer(service, session);
    if (!service->host.direct_boot_reports || !peer || peer->state != Q9_BT_DISCOVERING) return;
    if (q9_hog_open(&peer->hid, service->input, session, keyboard, mouse)) {
        retire(service, peer, 1);
        return;
    }
    enable_input(service, peer);
}

void q9_bt_disconnected(struct q9_bt_service *service, uint32_t session, uint32_t now)
{
    struct q9_bt_peer *peer = active_peer(service, session);
    if (peer) retry_or_retire(service, peer, 0, now);
}

int q9_bt_notification(struct q9_bt_service *service, uint32_t session, uint16_t handle,
                       const uint8_t *data, size_t size, uint32_t now)
{
    struct q9_bt_peer *peer = active_peer(service, session);
    if (!peer || peer->state != Q9_BT_READY) return 0;
    return q9_hog_notify(&peer->hid, session, handle, data, size, now);
}

void q9_bt_poll(struct q9_bt_service *service, uint32_t now)
{
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i) {
        struct q9_bt_peer *peer = &service->peers[i];
        if (!peer->state) continue;
        if (peer->state == Q9_BT_READY) {
            q9_hog_repeat(&peer->hid, now);
        } else if ((int32_t)(now - peer->deadline) >= 0) {
            if (peer->state == Q9_BT_RETRY) (void)start_link(service, peer, now);
            else if (peer->state == Q9_BT_CONNECTING) retry_or_retire(service, peer, 1, now);
            else retire(service, peer, 1);
        }
    }
}

void q9_bt_stop(struct q9_bt_service *service)
{
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i)
        retire(service, &service->peers[i], 1);
}
