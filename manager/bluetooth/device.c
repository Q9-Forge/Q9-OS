#include "device.h"
#include "q9errno.h"

static void status(struct q9_bt_device_runtime *device, int value)
{
    const struct q9_bt_device_platform *platform = &device->platform;
    uint32_t lock = platform->lock(platform->context);
    device->status = value;
    platform->unlock(platform->context, lock);
}

int q9_bt_device_runtime_init(struct q9_bt_device_runtime *device, const struct q9_bt_device_platform *platform)
{
    if (!device || !platform || !platform->open_key ||
        !platform->close_key || !platform->start_host || !platform->poll_host ||
        !platform->stop_host || !platform->lock || !platform->unlock ||
        !platform->start_protocol || !platform->poll_protocol || !platform->stop_protocol ||
        !platform->journal.read || !platform->journal.write || !platform->journal.remove)
        return -Q9_ERR_PARAM;
    *device = (struct q9_bt_device_runtime){.platform = *platform};
    return 0;
}

int q9_bt_device_runtime_control(struct q9_bt_device_runtime *device, unsigned operation, unsigned argument)
{
    const struct q9_bt_device_platform *platform = &device->platform;
    uint32_t lock = platform->lock(platform->context);
    int result;
    switch (operation) {
    case Q9_BT_DEVICE_ACQUIRE:
        if (argument != Q9_BT_WORKER_PROTOCOL) result = -Q9_ERR_PARAM;
        else if (device->busy) result = -Q9_ERR_DEVBSY;
        else {
            device->claimed = device->busy = 1;
            device->status = Q9_BT_DEVICE_IDLE;
            result = 0;
        }
        break;
    case Q9_BT_DEVICE_POLL:
        result = device->claimed ? device->status : -Q9_ERR_NOTRDY;
        break;
    case Q9_BT_DEVICE_RELEASE:
        device->claimed = 0;
        result = 0;
        break;
    default:
        result = -Q9_ERR_UNKSVC;
        break;
    }
    platform->unlock(platform->context, lock);
    return result;
}

static void stop(struct q9_bt_device_runtime *device)
{
    const struct q9_bt_device_platform *platform = &device->platform;
    if (device->worker_started) {
        platform->stop_protocol(platform->protocol);
        device->worker_started = 0;
    }
    if (device->host_started && platform->stop_host(platform->context)) return;
    device->host_started = 0;
    if (device->key_open) {
        q9_bt_bonds_close(&device->bonds);
        platform->close_key(platform->context);
        device->key_open = 0;
    }
    uint32_t lock = platform->lock(platform->context);
    /* Keep a failed claim exclusive until btserve closes its path. */
    if (!device->claimed) {
        device->busy = 0;
        device->failed = 0;
        device->status = Q9_BT_DEVICE_IDLE;
    }
    platform->unlock(platform->context, lock);
}

static int start(struct q9_bt_device_runtime *device)
{
    const struct q9_bt_device_platform *platform = &device->platform;
    struct q9_bt_bond_crypto crypto = {0};
    if (platform->open_key(platform->context, &crypto)) return -Q9_ERR_NOTRDY;
    device->key_open = 1;
    if (q9_bt_bonds_open(&device->bonds, &platform->journal, &crypto)) return -Q9_ERR_NOTRDY;
    /* The host may have allocated state even on a partial start. */
    device->host_started = 1;
    int result = platform->start_host(platform->context);
    return result > 0 ? -Q9_ERR_NOTRDY : result;
}

void q9_bt_device_runtime_step(struct q9_bt_device_runtime *device, uint32_t now)
{
    const struct q9_bt_device_platform *platform = &device->platform;
    uint32_t lock = platform->lock(platform->context);
    int claimed = device->claimed, busy = device->busy;
    platform->unlock(platform->context, lock);
    if (!busy) return;
    if (!claimed || device->failed) {
        stop(device);
        return;
    }
    int result = device->key_open ? 0 : start(device);
    if (!result) {
        result = platform->poll_host(platform->context);
        if (!result && !device->worker_started) return;
        if (result != 1) result = result < 0 ? result : -Q9_ERR_NOTRDY;
        else {
            if (!device->worker_started) {
                if (platform->start_protocol(platform->protocol, &device->bonds, now)) {
                    result = -Q9_ERR_NOTRDY;
                    goto failed;
                }
                device->worker_started = 1;
            }
            if (platform->poll_protocol(platform->protocol, now)) result = -Q9_ERR_NOTRDY;
        }
    }
    if (result == 1) {
        status(device, Q9_BT_DEVICE_READY);
        return;
    }

failed:
    status(device, result < 0 ? result : -Q9_ERR_NOTRDY);
    device->failed = 1;
    stop(device);
}
