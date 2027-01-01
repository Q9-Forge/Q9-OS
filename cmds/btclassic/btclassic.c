/* Classic Bluetooth console worker. USB runs inside IOMan; encrypted journal
 * I/O and HCI protocol processing run here in user state. */
#include "q9rt.h"
#include "q9bluetooth.h"
#include "q9io_abi.h"
#include <programs/user.h>
#include "../../manager/bluetooth/bond_files.h"
#include "../../manager/bluetooth/bond_wolf.h"
#include "../../manager/bluetooth/classic_hci.h"
#include <string.h>
#include "../../manager/network/common/entropy.h"

enum { TX_SLOTS = 12, RETRY_INQUIRY = 12000, STARTUP_TIMEOUT = 6000 };

struct outgoing {
    unsigned length;
    uint8_t data[32];
};

static struct {
    struct q9_classic_hci hci;
    struct q9_bt_classic classic;
    struct q9_hid_input normalized;
    struct q9_bt_bonds bonds;
    struct q9_bt_wolf_key_session key;
    struct outgoing tx[TX_SLOTS];
    unsigned head, count, reconnect_reports, channel_reports, inquiry_reports;
    int path;
} daemon;

static void wipe(void *memory, size_t size)
{
    volatile uint8_t *bytes = memory;
    while (size--) *bytes++ = 0;
}

static void record_state(const char *message, uint16_t mode)
{
    int log = q9_create("/dd/LOGS/btclassic.log", Q9_WRITE | mode, 3);
    if (log < 0) return;
    q9_putln(log, message);
    q9_close(log);
}

static void record_status(const char *message, unsigned result)
{
    int log = q9_create("/dd/LOGS/btclassic.log", Q9_WRITE | Q9A_MODE_APPEND, 3);
    if (log >= 0) {
        q9_puts(log, message);
        q9_puts(log, " ");
        q9_putu32(log, result);
        q9_putln(log, "");
        q9_close(log);
    }
}

static int failure(const char *message, int result)
{
    record_status(message, result < 0 ? (unsigned)-result : (unsigned)result);
    return -1;
}

static void report_reconnect(const uint8_t *event, unsigned length)
{
    if (!daemon.bonds.count || daemon.reconnect_reports >= 12 || length < 3) return;
    const char *message;
    unsigned status = event[2];
    switch (event[0]) {
    case 3: message = "Saved keyboard connection status"; break;
    case 5: message = "Saved keyboard disconnect";
        if (length >= 6 && !status) status = event[5];
        break;
    case 6: message = "Saved keyboard authentication status"; break;
    case 8: message = "Saved keyboard encryption status"; break;
    case 0x0f:
        if (length < 6 || event[4] != 5 || event[5] != 4 || !status) return;
        message = "Saved keyboard paging command status";
        break;
    default: return;
    }
    ++daemon.reconnect_reports;
    record_status(message, status);
}

static void report_channels(const uint8_t *packet, unsigned size)
{
    if (!daemon.bonds.count || daemon.channel_reports >= 12 || size < 12 ||
        packet[6] != 1 || packet[7]) return;
    unsigned signal = packet[8];
    ++daemon.channel_reports;
    if (signal == 2 && size >= 16)
        record_status("Saved keyboard incoming L2CAP service", packet[12] | (unsigned)packet[13] << 8);
    else if (signal == 3 && size >= 20)
        record_status("Saved keyboard L2CAP connection response", packet[16] | (unsigned)packet[17] << 8);
    else if (signal == 5 && size >= 18) {
        record_status("Saved keyboard L2CAP configuration source", packet[12] | (unsigned)packet[13] << 8);
        record_status("Saved keyboard L2CAP configuration result", packet[16] | (unsigned)packet[17] << 8);
    }
    else
        record_status("Saved keyboard L2CAP signal", signal);
}

static uint32_t monotonic_ms(void)
{
    return (uint32_t)call(Q9A_TICKS, 0, 0).value * 10U;
}

static int receive_key(void *context, uint8_t key[32])
{
    (void)context;
    for (;;) {
        int result = q9_read(daemon.path, key, Q9_BT_VAULT_KEY_SIZE);
        if (result == Q9_BT_VAULT_KEY_SIZE) return 0;
        if (result != -Q9_ERR_NOTRDY || q9_sleep(10)) return -1;
    }
}

static int choose_pin(void *context, uint32_t *pin)
{
    (void)context;
    uint32_t limit = UINT32_MAX - UINT32_MAX % 1000000U;
    uint32_t sample;
    do {
        if (wc_RNG_GenerateBlock(daemon.key.provider.rng, (uint8_t *)&sample, sizeof(sample)))
            return -1;
    } while (sample >= limit);
    *pin = sample % 1000000U;
    return 0;
}

static int enqueue(unsigned kind, const uint8_t *data, size_t size)
{
    if (daemon.count == TX_SLOTS || size >= sizeof(daemon.tx[0].data)) return -1;
    unsigned tail = (daemon.head + daemon.count) % TX_SLOTS;
    struct outgoing *packet = &daemon.tx[tail];
    packet->length = (unsigned)size + 1;
    packet->data[0] = (uint8_t)kind;
    for (size_t i = 0; i < size; ++i) packet->data[i + 1] = data[i];
    ++daemon.count;
    return 0;
}

static int send_command(void *context, const uint8_t *data, size_t size)
{ (void)context; return enqueue(Q9_BT_FRAME_COMMAND, data, size); }

static int send_acl(void *context, const uint8_t *data, size_t size)
{ (void)context; return enqueue(Q9_BT_FRAME_ACL, data, size); }

static int flush(void)
{
    while (daemon.count) {
        struct outgoing *packet = &daemon.tx[daemon.head];
        int result = q9_write(daemon.path, packet->data, packet->length);
        if (result == -Q9_ERR_EAGAIN) return 0;
        if (result != (int)packet->length) {
            if (packet->data[0] == Q9_BT_FRAME_COMMAND && packet->length >= 4)
                record_status("HCI command rejected by USB", packet->data[1] | (unsigned)packet->data[2] << 8);
            return failure("HCI write failed", result);
        }
        wipe(packet, sizeof(*packet));
        daemon.head = (daemon.head + 1) % TX_SLOTS;
        --daemon.count;
    }
    return 0;
}

static int console_report(void *context, const uint8_t report[8])
{
    (void)context;
    while (q9_hid_getchar(&daemon.normalized) >= 0) {}
    return enqueue(Q9_BT_FRAME_KEYBOARD, report, 8);
}

static int console_mouse(void *context, const uint8_t report[4])
{
    (void)context;
    while (q9_hid_mouse_event(&daemon.normalized) >= 0) {}
    return enqueue(Q9_BT_FRAME_MOUSE, report, 4);
}

static unsigned paired(void)
{
    unsigned devices = 0;
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i) {
        const struct q9_bt_peer *peer = &daemon.classic.service.peers[i];
        if (peer->state == Q9_BT_READY) {
            if (peer->hid.keyboard_value) devices |= Q9_BT_CLASSIC_KEYBOARD;
            if (peer->hid.mouse_value) devices |= Q9_BT_CLASSIC_MOUSE;
        }
    }
    return devices;
}

static int read_frame(uint32_t now, int *usb_ready)
{
    uint8_t frame[Q9_BT_FRAME_SIZE];
    int size = q9_read(daemon.path, frame, sizeof(frame));
    if (size <= 0) return failure("HCI read failed", size);
    int result = 0;
    switch (frame[0]) {
    case 0: break;
    case Q9_BT_FRAME_READY: *usb_ready = 1; break;
    case Q9_BT_FRAME_EVENT:
        if (size >= 4 && frame[1] == 2) daemon.inquiry_reports += frame[3];
        if (size == 7 && frame[1] == 0x0f && frame[5] == 1 && frame[6] == 4 && frame[3])
            record_status("Classic inquiry command status", frame[3]);
        report_reconnect(frame + 1, (unsigned)size - 1);
        q9_classic_hci_event(&daemon.hci, frame + 1, (size_t)size - 1, now);
        if (size == 4 && frame[1] == 1) {
            record_status("Classic inquiry responses", daemon.inquiry_reports);
            daemon.inquiry_reports = 0;
        }
        break;
    case Q9_BT_FRAME_ACL:
        report_channels(frame + 1, (unsigned)size - 1);
        q9_classic_hci_acl(&daemon.hci, frame + 1, (size_t)size - 1, now);
        break;
    default: result = -1; break;
    }
    wipe(frame, sizeof(frame));
    return result;
}

static int show_pin(void)
{
    for (unsigned i = 0; i < Q9_BT_PEERS; ++i) {
        uint32_t session = daemon.classic.service.peers[i].session;
        uint32_t pin;
        enum q9_bt_pair_kind kind;
        if (!q9_bt_pending(&daemon.classic.service, session, &kind, &pin)) continue;
        if (kind != Q9_BT_DISPLAY_PASSKEY) return q9_bt_reply(&daemon.classic.service, session, 0, 0);
        if (q9_classic_hci_devices(&daemon.hci, session) == Q9_BT_CLASSIC_MOUSE)
            return q9_bt_reply(&daemon.classic.service, session, 1, 0);
        char message[] = "Type 000000 on the Bluetooth keyboard and press Return.";
        for (unsigned j = 11; j > 5; pin /= 10) message[--j] = (char)('0' + pin % 10);
        q9_putln(1, message);
        return q9_bt_reply(&daemon.classic.service, session, 1, 0);
    }
    return 0;
}

static int pair_discovered(unsigned wanted, uint32_t now)
{
    struct q9_bt_identity candidate;
    unsigned matches = 0;
    for (unsigned i = 0;; ++i) {
        struct q9_bt_identity identity;
        unsigned devices;
        int found = q9_classic_hci_peripheral(&daemon.hci, i, &identity, &devices);
        if (found < 0) return found;
        if (!found) break;
        if (!(devices & wanted) || q9_bt_bonds_find(&daemon.bonds, &identity)) continue;
        candidate = identity;
        ++matches;
    }
    if (matches != 1) return 0;
    if (q9_bt_pair(&daemon.classic.service, &candidate, now)) return 0;
    record_state(wanted == Q9_BT_CLASSIC_MOUSE ? "Pairing Classic mouse" : "Pairing Classic keyboard",
                 Q9A_MODE_APPEND);
    return 1;
}

static int update_console(unsigned previous, unsigned connected)
{
    if ((previous & ~connected & Q9_BT_CLASSIC_KEYBOARD) &&
        enqueue(Q9_BT_FRAME_RELEASE_KEYS, NULL, 0)) return -1;
    if ((previous & ~connected & Q9_BT_CLASSIC_MOUSE) &&
        enqueue(Q9_BT_FRAME_RELEASE_MOUSE, NULL, 0)) return -1;
    if ((previous ^ connected) & Q9_BT_CLASSIC_KEYBOARD) {
        const char *message = connected & Q9_BT_CLASSIC_KEYBOARD ?
                              "Bluetooth keyboard connected" : "Bluetooth keyboard disconnected";
        q9_putln(1, message);
        record_state(message, Q9A_MODE_APPEND);
    }
    if ((previous ^ connected) & Q9_BT_CLASSIC_MOUSE) {
        const char *message = connected & Q9_BT_CLASSIC_MOUSE ?
                              "Bluetooth mouse connected" : "Bluetooth mouse disconnected";
        q9_putln(1, message);
        record_state(message, Q9A_MODE_APPEND);
    }
    return 0;
}

static int service(unsigned wanted)
{
    const struct q9_classic_hci_transport transport = {
        .command = send_command, .acl = send_acl, .random_pin = choose_pin,
        .keyboard = console_report, .mouse = console_mouse
    };
    struct q9_bt_classic_host host;
    if (q9_classic_hci_init(&daemon.hci, &daemon.classic, &transport, &host) ||
        q9_bt_classic_init(&daemon.classic, &daemon.normalized, &daemon.bonds, &host))
        return failure("Classic host initialization failed", 0);
    uint8_t protocol = Q9_BT_HCI_PROTOCOL;
    int bound = q9_write(daemon.path, &protocol, sizeof(protocol));
    if (bound != sizeof(protocol)) return failure("USB HCI bind failed", bound);
    int usb_ready = 0;
    uint32_t deadline = monotonic_ms() + STARTUP_TIMEOUT;
    while ((int32_t)(monotonic_ms() - deadline) < 0 && !usb_ready) {
        if (read_frame(monotonic_ms(), &usb_ready) || q9_sleep(1)) return -1;
    }
    if (!usb_ready) return failure("USB HCI enumeration timed out", 0);
    record_state("USB HCI controller enumerated", Q9A_MODE_APPEND);
    if (q9_classic_hci_start(&daemon.hci)) return failure("HCI reset could not start", 0);
    deadline = monotonic_ms() + STARTUP_TIMEOUT;
    int restored = 0, probing = 0;
    unsigned online = 0;
    uint32_t next_scan = monotonic_ms();
    for (;;) {
        uint32_t now = monotonic_ms();
        if (flush() || read_frame(now, &usb_ready)) return -1;
        int ready = q9_classic_hci_ready(&daemon.hci);
        if (ready < 0) return failure("HCI initialization rejected", daemon.hci.running);
        if (!ready && (int32_t)(now - deadline) >= 0)
            return failure("HCI initialization timed out", daemon.hci.running);
        if (ready && !restored) {
            if (q9_bt_restore(&daemon.classic.service, now) < 0) return -1;
            q9_putln(1, "Bluetooth service ready");
            record_state("Bluetooth service ready", Q9A_MODE_APPEND);
            if (wanted == Q9_BT_CLASSIC_MOUSE)
                record_state("Scanning for a discoverable Classic mouse", Q9A_MODE_APPEND);
            restored = 1;
        }
        if (online & wanted) wanted = 0;
        if (restored && wanted && !daemon.hci.paging) {
            if (probing && !daemon.hci.inquiry_pending) {
                if (pair_discovered(wanted, now) < 0) return -1;
                probing = 0;
                next_scan = now + RETRY_INQUIRY;
            }
            if (!probing && !daemon.hci.paging && (int32_t)(now - next_scan) >= 0) {
                if (q9_classic_hci_inquire(&daemon.hci)) return -1;
                probing = 1;
            }
        }
        if (show_pin()) return -1;
        q9_bt_poll(&daemon.classic.service, now);
        unsigned connected = paired();
        if (update_console(online, connected)) return -1;
        online = connected;
        if (q9_sleep(1)) return 0;
    }
}

int32_t q9_main_native(const char *args, uint32_t length)
{
    while (length && *args == ' ') { ++args; --length; }
    while (length && (args[length - 1] == '\r' || !args[length - 1] || args[length - 1] == ' ')) --length;
    unsigned wanted = length == 5 && !memcmp(args, "mouse", 5) ? Q9_BT_CLASSIC_MOUSE : 0;
    if (length && !wanted) return Q9_ERR_PARAM;
    q9_close(0);
    record_state("Bluetooth worker started", 0);
    daemon.path = q9_open(Q9_BT_DEVICE, Q9_UPDATE);
    if (daemon.path < 0) return -daemon.path;
    struct q9_bt_bond_files paths = {{"/dd/SYS/btclassic.0", "/dd/SYS/btclassic.1"}};
    struct q9_bt_bond_io io;
    q9_bt_bond_files_io(&io, &paths);
    WC_RNG rng;
    int result = -1;
    if (!wc_InitRng(&rng)) {
        daemon.key = (struct q9_bt_wolf_key_session){.load = receive_key, .provider = {.rng = &rng}};
        struct q9_bt_bond_crypto crypto;
        if (!q9_bt_wolf_key_open(&daemon.key, &crypto)) {
            record_state("Bluetooth vault key received", Q9A_MODE_APPEND);
            if (!q9_bt_bonds_open(&daemon.bonds, &io, &crypto)) {
                result = service(wanted ? wanted : daemon.bonds.count ? 0 : Q9_BT_CLASSIC_KEYBOARD);
                if (daemon.classic.service.host.disconnect) q9_bt_classic_stop(&daemon.classic);
                q9_bt_bonds_close(&daemon.bonds);
            } else failure("Encrypted Bluetooth bond journal unavailable", 0);
            q9_bt_wolf_key_close(&daemon.key);
        }
        wc_FreeRng(&rng);
    }
    int path = daemon.path;
    wipe(&daemon, sizeof(daemon));
    (void)q9_close(path);
    if (result) record_state("Bluetooth worker stopped with error", Q9A_MODE_APPEND);
    return result ? Q9_ERR_NOTRDY : 0;
}
