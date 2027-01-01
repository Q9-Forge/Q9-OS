#include "classic_hci.h"

enum {
    IDLE, PAGING, CONNECTED, AUTHENTICATING, PIN_REQUEST, ENCRYPTING,
    ENCRYPTED, CONTROL_CHANNEL, BOOT_PROTOCOL, INTERRUPT_CHANNEL, HID_READY, CLOSING
};
enum {
    RESET = 0x0c03, INQUIRY = 0x0401, CREATE_CONNECTION = 0x0405, CANCEL_CONNECTION = 0x0408,
    DISCONNECT = 0x0406, REPLY_LINK_KEY = 0x040b, REJECT_LINK_KEY = 0x040c,
    REPLY_PIN = 0x040d, REJECT_PIN = 0x040e, AUTHENTICATE = 0x0411, ENCRYPT = 0x0413
};
enum {
    INQUIRY_COMPLETE = 1, INQUIRY_RESULT = 2, CONNECTION_COMPLETE = 3,
    DISCONNECTION_COMPLETE = 5, AUTHENTICATION_COMPLETE = 6,
    ENCRYPTION_CHANGE = 8, COMMAND_COMPLETE = 0x0e, COMMAND_STATUS = 0x0f,
    PIN_CODE_REQUEST = 0x16, LINK_KEY_REQUEST = 0x17, LINK_KEY_NOTIFICATION = 0x18
};
enum {
    SIGNALING = 1, CONNECT_REQUEST = 2, CONNECT_RESPONSE = 3, CONFIG_REQUEST = 4,
    CONFIG_RESPONSE = 5, DISCONNECT_REQUEST = 6, DISCONNECT_RESPONSE = 7,
    ECHO_REQUEST = 8, ECHO_RESPONSE = 9, INFORMATION_REQUEST = 10, INFORMATION_RESPONSE = 11,
    COMMAND_REJECT = 1, CONTROL_PSM = 0x11, INTERRUPT_PSM = 0x13, MIN_CID = 0x40
};

static void copy(uint8_t *out, const uint8_t *data, size_t size)
{
    while (size--) *out++ = *data++;
}

static void wipe(void *memory, size_t size)
{
    volatile uint8_t *out = memory;
    while (size--) *out++ = 0;
}

static uint16_t read16(const uint8_t *bytes)
{
    return bytes[0] | (uint16_t)bytes[1] << 8;
}

static void write16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static int same_address(const struct q9_classic_hci_link *link, const uint8_t *address)
{
    for (unsigned i = 0; i < sizeof(link->peer); ++i)
        if (link->peer[i] != address[i]) return 0;
    return 1;
}

static int peripheral_index(const struct q9_classic_hci *host, const uint8_t address[6])
{
    for (unsigned i = 0; i < host->discovered_count; ++i) {
        const uint8_t *known = host->discovered[i].address;
        unsigned j = 0;
        while (j < 6 && known[j] == address[j]) ++j;
        if (j == 6) return (int)i;
    }
    return -1;
}

static int send_command(struct q9_classic_hci *host, uint16_t opcode, const uint8_t *data, unsigned size)
{
    uint8_t packet[26];
    if (size > sizeof(packet) - 3) return -1;
    write16(packet, opcode);
    packet[2] = (uint8_t)size;
    copy(packet + 3, data, size);
    int result = host->transport.command(host->transport.context, packet, size + 3);
    wipe(packet, sizeof(packet));
    return result;
}

static int send_acl(struct q9_classic_hci *host, const struct q9_classic_hci_link *link, uint16_t cid, const uint8_t *data, size_t length)
{
    uint8_t packet[31];
    if (length > sizeof(packet) - 8 || !link->has_handle) return -1;
    write16(packet, link->handle | 0x2000);
    write16(packet + 2, (uint16_t)(length + 4));
    write16(packet + 4, (uint16_t)length);
    write16(packet + 6, cid);
    copy(packet + 8, data, length);
    return host->transport.acl(host->transport.context, packet, length + 8);
}

static int signal(struct q9_classic_hci *host, const struct q9_classic_hci_link *link, uint8_t code, uint8_t id,
                  const uint8_t *data, size_t length)
{
    uint8_t packet[23];
    if (!id || length > sizeof(packet) - 4) return -1;
    packet[0] = code;
    packet[1] = id;
    write16(packet + 2, (uint16_t)length);
    copy(packet + 4, data, length);
    return send_acl(host, link, SIGNALING, packet, length + 4);
}

static uint8_t next_signal(struct q9_classic_hci_link *link)
{
    if (!++link->signal_id) ++link->signal_id;
    return link->signal_id;
}

static struct q9_classic_hci_link *link_for_session(struct q9_classic_hci *host, uint32_t session)
{
    if (session)
        for (unsigned i = 0; i < Q9_BT_PEERS; ++i)
            if (host->links[i].session == session) return &host->links[i];
    return NULL;
}

static struct q9_classic_hci_link *link_for_address(struct q9_classic_hci *host, const uint8_t *address)
{
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i)
        if (host->links[i].session && same_address(&host->links[i], address)) return &host->links[i];
    return NULL;
}

static struct q9_classic_hci_link *link_for_handle(struct q9_classic_hci *host, uint16_t handle)
{
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i)
        if (host->links[i].has_handle && host->links[i].handle == (handle & 0x0fff))
            return &host->links[i];
    return NULL;
}

static void clear_link(struct q9_classic_hci *host, struct q9_classic_hci_link *link)
{
    if (host->paging == link) host->paging = NULL;
    wipe(link, sizeof(*link));
}

static int connect_peer(void *context, uint32_t session, const uint8_t address[6])
{
    struct q9_classic_hci *host = context;
    if (host->running != 2 || host->paging || host->inquiry_pending) return -1;
    if (link_for_address(host, address)) return -1;
    struct q9_classic_hci_link *link = NULL;
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i)
        if (!host->links[i].session) { link = &host->links[i]; break; }
    if (!link) return -1;
    uint8_t params[13] = {0};
    copy(params, address, 6);
    write16(params + 6, 0x0008); /* DM1 is available on legacy BR/EDR controllers. */
    params[8] = 1;
    int known = peripheral_index(host, address);
    if (known >= 0) {
        const struct q9_classic_peripheral *peripheral = &host->discovered[known];
        params[8] = peripheral->repetition_mode;
        write16(params + 10, peripheral->clock_offset | 0x8000);
    }
    if (send_command(host, CREATE_CONNECTION, params, sizeof(params))) return -1;
    copy(link->peer, address, sizeof(link->peer));
    link->session = session;
    link->state = PAGING;
    host->paging = link;
    link->devices = known >= 0 ? host->discovered[known].devices : Q9_BT_CLASSIC_KEYBOARD;
    struct q9_bt_identity identity = {.type = Q9_BT_ID_CLASSIC};
    copy(identity.address, address, sizeof(identity.address));
    if (!q9_bt_classic_saved_key(host->device, &identity, &link->key)) {
        link->remembered = link->has_key = 1;
        link->devices = link->key.devices;
    }
    return 0;
}

static int secure_peer(void *context, uint32_t session, const struct q9_bt_classic_key *key)
{
    struct q9_classic_hci *host = context;
    struct q9_classic_hci_link *link = link_for_session(host, session);
    if (!link || link->state != CONNECTED) return -1;
    uint8_t params[2];
    write16(params, link->handle);
    if (key) {
        link->remembered = link->has_key = 1;
        link->key = *key;
        link->devices = key->devices;
    }
    if (send_command(host, AUTHENTICATE, params, sizeof(params))) return -1;
    link->state = AUTHENTICATING;
    return 0;
}

static int answer(void *context, uint32_t session, int accept, uint32_t pin)
{
    struct q9_classic_hci *host = context;
    struct q9_classic_hci_link *link = link_for_session(host, session);
    if (!link || link->state != PIN_REQUEST) return -1;
    if (!accept) return send_command(host, REJECT_PIN, link->peer, sizeof(link->peer));
    if (pin != link->pin) return -1;
    uint8_t params[23] = {0};
    copy(params, link->peer, sizeof(link->peer));
    params[6] = link->devices == Q9_BT_CLASSIC_MOUSE ? 4 : 6;
    for (unsigned n = 7 + params[6]; n > 7; pin /= 10) params[--n] = (uint8_t)('0' + pin % 10);
    int result = send_command(host, REPLY_PIN, params, sizeof(params));
    wipe(params, sizeof(params));
    if (result) return result;
    link->pin = 0;
    link->pin_accepted = 1;
    link->state = AUTHENTICATING;
    return 0;
}

static int open_channel(struct q9_classic_hci *host, struct q9_classic_hci_link *link, unsigned index)
{
    struct q9_classic_channel *channel = &link->channels[index];
    channel->local = (uint16_t)(MIN_CID + index);
    channel->pending_connect = next_signal(link);
    uint8_t data[4];
    write16(data, index ? INTERRUPT_PSM : CONTROL_PSM);
    write16(data + 2, channel->local);
    if (signal(host, link, CONNECT_REQUEST, channel->pending_connect, data, sizeof(data))) return -1;
    link->state = index ? INTERRUPT_CHANNEL : CONTROL_CHANNEL;
    return 0;
}

static int open_hid(void *context, uint32_t session)
{
    struct q9_classic_hci *host = context;
    struct q9_classic_hci_link *link = link_for_session(host, session);
    if (!link || link->state != ENCRYPTED) return -1;
    return open_channel(host, link, 0);
}

static void disconnect_peer(void *context, uint32_t session)
{
    struct q9_classic_hci *host = context;
    struct q9_classic_hci_link *link = link_for_session(host, session);
    if (!link || link->state == CLOSING || link->state == IDLE) return;
    int status;
    if (link->state == PAGING) {
        status = send_command(host, CANCEL_CONNECTION, link->peer, sizeof(link->peer));
    } else {
        uint8_t params[3] = {0, 0, 0x13};
        write16(params, link->handle);
        status = send_command(host, DISCONNECT, params, sizeof(params));
    }
    wipe(&link->key, sizeof(link->key));
    link->has_key = 0;
    link->pin = 0;
    link->state = CLOSING;
    if (status) host->running = 0;
}

int q9_classic_hci_init(struct q9_classic_hci *host, struct q9_bt_classic *device,
                        const struct q9_classic_hci_transport *transport,
                        struct q9_bt_classic_host *backend)
{
    if (!host || !device || !transport || !backend || !transport->acl ||
        !transport->command || !transport->random_pin) return -1;
    *host = (struct q9_classic_hci){.transport = *transport, .device = device};
    *backend = (struct q9_bt_classic_host){host, connect_peer, secure_peer, answer, open_hid, disconnect_peer};
    return 0;
}

int q9_classic_hci_start(struct q9_classic_hci *host)
{
    if (host->running || send_command(host, RESET, NULL, 0)) return -1;
    host->running = 1;
    return 0;
}

int q9_classic_hci_ready(const struct q9_classic_hci *host)
{
    return host->running == 2 ? 1 : host->running ? 0 : -1;
}

int q9_classic_hci_inquire(struct q9_classic_hci *host)
{
    static const uint8_t params[] = {0x33, 0x8b, 0x9e, 5, 0}; /* GIAC, 6.4 seconds. */
    if (host->running != 2 || host->paging || host->inquiry_pending ||
        send_command(host, INQUIRY, params, sizeof(params))) return -1;
    host->discovered_count = 0;
    host->inquiry_pending = 1;
    return 0;
}

int q9_classic_hci_peripheral(const struct q9_classic_hci *host, unsigned index,
                             struct q9_bt_identity *identity, unsigned *devices)
{
    if (!identity || !devices || host->inquiry_pending) return -1;
    if (index >= host->discovered_count) return 0;
    identity->type = Q9_BT_ID_CLASSIC;
    copy(identity->address, host->discovered[index].address, sizeof(identity->address));
    *devices = host->discovered[index].devices;
    return 1;
}

int q9_classic_hci_keyboard(const struct q9_classic_hci *host, unsigned index,
                            struct q9_bt_identity *identity)
{
    if (!identity || host->inquiry_pending) return -1;
    for (unsigned i = 0; i < host->discovered_count; ++i) {
        unsigned devices;
        if (!(host->discovered[i].devices & Q9_BT_CLASSIC_KEYBOARD)) continue;
        if (!index--) return q9_classic_hci_peripheral(host, i, identity, &devices);
    }
    return 0;
}

unsigned q9_classic_hci_devices(struct q9_classic_hci *host, uint32_t session)
{
    const struct q9_classic_hci_link *link = link_for_session(host, session);
    return link ? link->devices : 0;
}

void q9_classic_hci_stop(struct q9_classic_hci *host)
{
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i) {
        struct q9_classic_hci_link *link = &host->links[i];
        if (link->session) disconnect_peer(host, link->session);
        clear_link(host, link);
    }
    host->running = 0;
    host->inquiry_pending = host->discovered_count = 0;
}

static void inquiry_result(struct q9_classic_hci *host, const uint8_t *data, size_t size)
{
    enum { RECORD = 14, CLASS = 9, CLOCK = 12 };
    if (!host->inquiry_pending || !size || size != 1 + (size_t)data[0] * RECORD) return;
    size_t end = size;
    for (size_t offset = 1; offset < end; offset += RECORD) {
        const uint8_t *record = data + offset;
        unsigned devices = ((record[CLASS] & 0x40) ? Q9_BT_CLASSIC_KEYBOARD : 0) |
                           ((record[CLASS] & 0x80) ? Q9_BT_CLASSIC_MOUSE : 0);
        if ((record[CLASS + 1] & 0x1f) != 5 || !devices || record[6] > 2)
            continue;
        int index = peripheral_index(host, record);
        if (index < 0) {
            if (host->discovered_count == Q9_CLASSIC_DISCOVERED) continue;
            index = (int)host->discovered_count++;
        }
        struct q9_classic_peripheral *peripheral = &host->discovered[index];
        copy(peripheral->address, record, 6);
        peripheral->repetition_mode = record[6];
        peripheral->devices = (uint8_t)devices;
        peripheral->clock_offset = read16(record + CLOCK) & 0x7fff;
    }
}

static void connection_complete(struct q9_classic_hci *host, struct q9_classic_hci_link *link, const uint8_t *data, uint32_t now)
{
    if ((link->state != PAGING && link->state != CLOSING) || !same_address(link, data + 3)) return;
    uint32_t session = link->session;
    if (host->paging == link) host->paging = NULL;
    if (data[0]) {
        clear_link(host, link);
        q9_bt_classic_connected(host->device, session, -1, now);
        return;
    }
    int canceled = link->state == CLOSING;
    link->handle = read16(data + 1) & 0x0fff;
    link->has_handle = 1;
    link->state = CONNECTED;
    if (canceled || data[9] != 1 || link->handle > 0x0eff) {
        disconnect_peer(host, session);
        return;
    }
    q9_bt_classic_connected(host->device, session, 0, now);
}

static void key_request(struct q9_classic_hci *host, struct q9_classic_hci_link *link, const uint8_t *address)
{
    uint8_t reply[22];
    copy(reply, address, 6);
    int accept = link && same_address(link, address) && link->remembered && link->has_key &&
                 (link->state == PAGING || link->state == CONNECTED || link->state == AUTHENTICATING);
    if (accept) copy(reply + 6, link->key.value, sizeof(link->key.value));
    if (send_command(host, accept ? REPLY_LINK_KEY : REJECT_LINK_KEY, reply, accept ? 22 : 6))
        host->running = 0;
    wipe(reply, sizeof(reply));
}

static void request_pin(struct q9_classic_hci *host, struct q9_classic_hci_link *link, const uint8_t *address, uint32_t now)
{
    if (link && link->state == AUTHENTICATING && !link->remembered && !link->pin_accepted &&
        same_address(link, address) &&
        (link->devices == Q9_BT_CLASSIC_MOUSE || !host->transport.random_pin(host->transport.context, &link->pin)) &&
        link->pin <= 999999) {
        link->state = PIN_REQUEST;
        q9_bt_classic_challenge(host->device, link->session, Q9_BT_DISPLAY_PASSKEY, link->pin, now);
        return;
    }
    if (send_command(host, REJECT_PIN, address, 6)) host->running = 0;
    if (link) disconnect_peer(host, link->session);
}

static void secured(struct q9_classic_hci *host, struct q9_classic_hci_link *link, uint32_t now)
{
    if (!link->encrypted || !link->has_key || link->state != ENCRYPTING) return;
    link->state = ENCRYPTED;
    q9_bt_classic_secured(host->device, link->session, link->peer, 1, 1,
                          link->remembered ? NULL : &link->key, now);
    wipe(&link->key, sizeof(link->key));
    link->has_key = 0;
}

void q9_classic_hci_event(struct q9_classic_hci *host, const uint8_t *packet, size_t size, uint32_t now)
{
    if (!host->running || !packet || size < 2 || packet[1] != size - 2) return;
    const uint8_t *data = packet + 2;
    size_t length = size - 2;
    struct q9_classic_hci_link *link = NULL;
    switch (packet[0]) {
    case CONNECTION_COMPLETE:
        if (length == 11) link = link_for_address(host, data + 3);
        break;
    case LINK_KEY_REQUEST: case PIN_CODE_REQUEST: case LINK_KEY_NOTIFICATION:
        if (length >= 6) link = link_for_address(host, data);
        break;
    case DISCONNECTION_COMPLETE: case AUTHENTICATION_COMPLETE: case ENCRYPTION_CHANGE:
        if (length >= 3) link = link_for_handle(host, read16(data + 1));
        break;
    case COMMAND_STATUS:
        if (length == 4 && read16(data + 2) == CREATE_CONNECTION) link = host->paging;
        break;
    case COMMAND_COMPLETE:
        if (length == 10 && read16(data + 1) == CANCEL_CONNECTION && !data[3] &&
            host->paging && host->paging->state == CLOSING && same_address(host->paging, data + 4))
            clear_link(host, host->paging);
        break;
    default: break;
    }
    uint32_t session = link ? link->session : 0;
    if (!link && packet[0] != INQUIRY_COMPLETE && packet[0] != INQUIRY_RESULT &&
        packet[0] != COMMAND_COMPLETE && packet[0] != COMMAND_STATUS &&
        packet[0] != LINK_KEY_REQUEST && packet[0] != PIN_CODE_REQUEST) return;
    switch (packet[0]) {
    case INQUIRY_COMPLETE:
        if (host->inquiry_pending && length == 1) {
            host->inquiry_pending = 0;
            if (data[0]) host->discovered_count = 0;
        }
        break;
    case INQUIRY_RESULT:
        inquiry_result(host, data, length);
        break;
    case COMMAND_COMPLETE:
        if (length >= 4 && read16(data + 1) == RESET && host->running == 1)
            host->running = data[3] ? 0 : 2;
        break;
    case COMMAND_STATUS:
        if (length == 4 && data[0] && read16(data + 2) == INQUIRY)
            host->inquiry_pending = host->discovered_count = 0;
        if (length == 4 && data[0] && read16(data + 2) == CREATE_CONNECTION && link && link->state == PAGING) {
            clear_link(host, link);
            q9_bt_classic_connected(host->device, session, -1, now);
        }
        break;
    case CONNECTION_COMPLETE:
        if (link) connection_complete(host, link, data, now);
        break;
    case DISCONNECTION_COMPLETE:
        if (length == 4 && !data[0] && link->has_handle && (read16(data + 1) & 0x0fff) == link->handle) {
            clear_link(host, link);
            q9_bt_classic_disconnected(host->device, session, now);
        }
        break;
    case LINK_KEY_REQUEST:
        if (length == 6) key_request(host, link, data);
        break;
    case PIN_CODE_REQUEST:
        if (length == 6) request_pin(host, link, data, now);
        break;
    case LINK_KEY_NOTIFICATION:
        if (length == 23 && same_address(link, data) && link->pin_accepted &&
            !link->remembered && !link->has_key && data[22] == 0 &&
            (link->state == AUTHENTICATING || link->state == ENCRYPTING)) {
            link->key.type = data[22];
            link->key.devices = (uint8_t)link->devices;
            copy(link->key.value, data + 6, sizeof(link->key.value));
            link->has_key = 1;
            secured(host, link, now);
        }
        break;
    case AUTHENTICATION_COMPLETE:
        if (length == 3 && link->state == AUTHENTICATING && (read16(data + 1) & 0x0fff) == link->handle) {
            uint8_t params[3] = {data[1], data[2], 1};
            if (data[0] || !(link->remembered ? link->has_key : link->pin_accepted) ||
                send_command(host, ENCRYPT, params, sizeof(params)))
                disconnect_peer(host, session);
            else link->state = ENCRYPTING;
        }
        break;
    case ENCRYPTION_CHANGE:
        if (length != 4 || !link->has_handle || (read16(data + 1) & 0x0fff) != link->handle) break;
        if (data[0] || !data[3]) {
            /* Drop keyboard input immediately when link encryption is lost. */
            q9_bt_classic_secured(host->device, session, link->peer, 0, 0, NULL, now);
            disconnect_peer(host, session);
        } else if (link->state == ENCRYPTING) {
            link->encrypted = 1;
            secured(host, link, now);
        }
        break;
    }
}

static int channel_ready(struct q9_classic_hci *host, struct q9_classic_hci_link *link, struct q9_classic_channel *channel)
{
    if (!channel->configured || !channel->peer_configured) return 0;
    if (channel == &link->channels[0] && link->state == CONTROL_CHANNEL) {
        const uint8_t boot = 0x70;
        if (send_acl(host, link, channel->remote, &boot, 1)) return -1;
        link->state = BOOT_PROTOCOL;
    } else if (channel == &link->channels[1] && link->state == INTERRUPT_CHANNEL) {
        link->state = HID_READY;
        q9_bt_classic_hid_ready(host->device, link->session, link->devices);
    }
    return 0;
}

static int handle_signal(struct q9_classic_hci *host, struct q9_classic_hci_link *link, uint8_t code, uint8_t id,
                         const uint8_t *data, size_t size, uint32_t now)
{
    uint8_t reply[8];
    if (!id) return -1;
    switch (code) {
    case CONNECT_RESPONSE: {
        if (size != 8) return -1;
        struct q9_classic_channel *channel = link->state == CONTROL_CHANNEL ? &link->channels[0] :
                                              link->state == INTERRUPT_CHANNEL ? &link->channels[1] : NULL;
        if (!channel || id != channel->pending_connect || read16(data + 2) != channel->local)
            return -1;
        unsigned result = read16(data + 4);
        if (result == 1) return 0;
        if (result || read16(data) < MIN_CID) return -1;
        channel->remote = read16(data);
        channel->pending_connect = 0;
        channel->pending_config = next_signal(link);
        write16(reply, channel->remote);
        write16(reply + 2, 0);
        return signal(host, link, CONFIG_REQUEST, channel->pending_config, reply, 4);
    }
    case CONFIG_REQUEST: {
        if (size < 4 || read16(data + 2)) return -1;
        struct q9_classic_channel *channel = read16(data) == link->channels[0].local ? &link->channels[0] :
                                              read16(data) == link->channels[1].local ? &link->channels[1] : NULL;
        if (!channel || !channel->remote) return -1;
        for (size_t offset = 4; offset < size;) {
            if (size - offset < 2 || data[offset + 1] > size - offset - 2) return -1;
            if (data[offset] == 1) {
                if (data[offset + 1] != 2 || read16(data + offset + 2) < 48) return -1;
            } else if (data[offset] != 2 && !(data[offset] & 0x80)) {
                return -1; /* Only Basic Mode and its default options are supported. */
            }
            offset += 2 + data[offset + 1];
        }
        write16(reply, channel->remote);
        write16(reply + 2, 0);
        write16(reply + 4, 0);
        if (signal(host, link, CONFIG_RESPONSE, id, reply, 6)) return -1;
        channel->peer_configured = 1;
        return channel_ready(host, link, channel);
    }
    case CONFIG_RESPONSE: {
        if (size < 6 || read16(data + 2)) return -1;
        struct q9_classic_channel *channel = link->state == CONTROL_CHANNEL ? &link->channels[0] :
                                              link->state == INTERRUPT_CHANNEL ? &link->channels[1] : NULL;
        if (!channel || id != channel->pending_config || read16(data) != channel->local) return -1;
        if (read16(data + 4) == 4) return 0;
        if (read16(data + 4)) return -1;
        channel->pending_config = 0;
        channel->configured = 1;
        return channel_ready(host, link, channel);
    }
    case DISCONNECT_REQUEST:
        if (size != 4) return -1;
        if (signal(host, link, DISCONNECT_RESPONSE, id, data, size)) return -1;
        q9_bt_classic_secured(host->device, link->session, link->peer, 0, 0, NULL, now);
        return -1;
    case ECHO_REQUEST:
        return signal(host, link, ECHO_RESPONSE, id, data, size);
    case INFORMATION_REQUEST:
        if (size != 2) return -1;
        copy(reply, data, 2);
        write16(reply + 2, 1);
        return signal(host, link, INFORMATION_RESPONSE, id, reply, 4);
    case ECHO_RESPONSE:
    case INFORMATION_RESPONSE:
    case DISCONNECT_RESPONSE:
        return 0;
    case COMMAND_REJECT:
        return -1;
    default:
        write16(reply, 0);
        return signal(host, link, COMMAND_REJECT, id, reply, 2);
    }
}

void q9_classic_hci_acl(struct q9_classic_hci *host, const uint8_t *packet, size_t size, uint32_t now)
{
    if (!packet || size < 4) return;
    struct q9_classic_hci_link *link = link_for_handle(host, read16(packet));
    if (!link || link->state < ENCRYPTED || link->state == CLOSING ||
        (read16(packet) & 0x0fff) != link->handle || (read16(packet) & 0xc000) ||
        read16(packet + 2) != size - 4) return;
    unsigned boundary = (read16(packet) >> 12) & 3;
    if (boundary != 1) {
        link->received = link->expected = 0;
        if (size < 8 || boundary == 3) return;
        link->expected = (size_t)read16(packet + 4) + 4;
    }
    if (!link->expected || link->expected > sizeof(link->receive) ||
        size - 4 > link->expected - link->received) {
        link->expected = link->received = 0;
        return;
    }
    copy(link->receive + link->received, packet + 4, size - 4);
    link->received += size - 4;
    if (link->received != link->expected) return;
    size_t length = link->received - 4;
    const uint8_t *data = link->receive + 4;
    uint16_t cid = read16(link->receive + 2);
    link->received = link->expected = 0;
    if (cid == SIGNALING) {
        while (length >= 4) {
            size_t command_length = read16(data + 2);
            if (command_length > length - 4 || handle_signal(host, link, data[0], data[1],
                                                              data + 4, command_length, now)) {
                disconnect_peer(host, link->session);
                return;
            }
            data += command_length + 4;
            length -= command_length + 4;
        }
    } else if (cid == link->channels[0].local && link->state == BOOT_PROTOCOL) {
        if (length != 1 || data[0] || open_channel(host, link, 1)) disconnect_peer(host, link->session);
    } else if (cid == link->channels[1].local && link->state == HID_READY) {
        int accepted = q9_bt_classic_input(host->device, link->session, data, length, now);
        if (accepted > 0 && data[1] == Q9_BT_CLASSIC_KEYBOARD && host->transport.keyboard &&
            host->transport.keyboard(host->transport.context, data + 2))
            disconnect_peer(host, link->session);
        if (accepted > 0 && data[1] == Q9_BT_CLASSIC_MOUSE && host->transport.mouse) {
            const uint8_t report[4] = {data[2], data[3], data[4], length > 5 ? data[5] : 0};
            if (host->transport.mouse(host->transport.context, report))
                disconnect_peer(host, link->session);
        }
    }
}
