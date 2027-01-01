#include "host/ble_hs.h"
#include "nimble_host.h"
#include "nimble/nimble_port.h"
#include "host/ble_hs_id.h"
#include "host/ble_sm.h"
#include "host/ble_store.h"
#include "../../include/q9errno.h"

#if MYNEWT_VAL(BLE_HS_AUTO_START) || MYNEWT_VAL(BLE_STORE_CONFIG_PERSIST) || !MYNEWT_VAL(BLE_SM_SC)
#error "Q9 requires manual NimBLE startup, a volatile store, and Secure Connections"
#endif

/* NimBLE has a single global host and default event queue. */
static struct q9_bt_nimble_host *active;
static int initialized;

extern void ble_store_config_init(void);

static int drain_events(void)
{
    struct ble_npl_eventq *queue = nimble_port_get_dflt_eventq();
    for (unsigned count = 0; count < 16; ++count) {
        struct ble_npl_event *event = ble_npl_eventq_get(queue, 0);
        if (!event) return 0;
        ble_npl_event_run(event);
    }
    return !ble_npl_eventq_is_empty(queue);
}

static void synced(void)
{
    uint8_t address[6];
    int nonzero = 0;
    /* Use the controller's persistent public identity for this profile. */
    if (!ble_hs_id_copy_addr(BLE_ADDR_PUBLIC, address, NULL))
        for (unsigned i = 0; i < sizeof(address); ++i) nonzero |= address[i];
    active->synced = nonzero != 0;
    if (!active->synced) active->fault = 1;
}

static void reset(int reason)
{
    (void)reason;
    active->synced = 0;
    active->fault = 1;
}

static void stopped(int status, void *arg)
{
    struct q9_bt_nimble_host *host = arg;
    host->stop_error = status;
    host->stopped = 1;
}

int q9_bt_nimble_host_prepare(void)
{
    if (!ble_npl_os_started()) return -Q9_ERR_NOTRDY;
    if (!initialized) {
        nimble_port_init();
        ble_store_config_init();
        initialized = 1;
    }
    return 0;
}

int q9_bt_nimble_host_start(struct q9_bt_nimble_host *host)
{
    if (!host || active || q9_bt_nimble_host_prepare()) return -Q9_ERR_NOTRDY;
    if (ble_store_clear()) return -Q9_ERR_NOTRDY;
    *host = (struct q9_bt_nimble_host){.running = 1};
    active = host;
    ble_hs_cfg.sync_cb = synced;
    ble_hs_cfg.reset_cb = reset;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_KEYBOARD_DISPLAY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    /* Q9 prompts before accepting Just Works. Passkey pairing still uses
     * authentication whenever the peer supports it. */
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    return ble_hs_start() ? -Q9_ERR_NOTRDY : 0;
}

int q9_bt_nimble_host_poll(struct q9_bt_nimble_host *host)
{
    if (active != host || !host->running || host->stopping) return -Q9_ERR_NOTRDY;
    drain_events();
    if (host->fault) return -Q9_ERR_NOTRDY;
    return host->synced && ble_hs_synced();
}

int q9_bt_nimble_host_stop(struct q9_bt_nimble_host *host)
{
    if (!active && !host->running) return 0;
    if (active != host) return -Q9_ERR_NOTRDY;
    if (!host->stopping) {
        host->stopping = 1;
        int result = ble_hs_stop(&host->stop_listener, stopped, host);
        if (result == BLE_HS_EALREADY) host->stopped = 1;
        else if (result && result != BLE_HS_EBUSY) {
            host->stopping = 0;
            return -Q9_ERR_NOTRDY;
        }
    }
    if (drain_events() || !host->stopped) return 1;
    if (host->stop_error || ble_store_clear()) return -Q9_ERR_NOTRDY;
    ble_hs_cfg.sync_cb = NULL;
    ble_hs_cfg.reset_cb = NULL;
    active = NULL;
    *host = (struct q9_bt_nimble_host){0};
    return 0;
}
