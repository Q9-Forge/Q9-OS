#include "native_runtime.h"
#include "../../include/q9errno.h"

static uint32_t lock(void *context)
{
    const struct q9_bt_native_runtime *runtime = context;
    return runtime->config.scheduler.enter(runtime->config.scheduler.context);
}

static void unlock(void *context, uint32_t state)
{
    const struct q9_bt_native_runtime *runtime = context;
    runtime->config.scheduler.leave(runtime->config.scheduler.context, state);
}

static int open_key(void *context, struct q9_bt_bond_crypto *crypto)
{
    const struct q9_bt_native_runtime *runtime = context;
    return runtime->config.open_key(runtime->config.key_context, crypto);
}

static void close_key(void *context)
{
    const struct q9_bt_native_runtime *runtime = context;
    runtime->config.close_key(runtime->config.key_context);
}

static int passkey(void *context, uint32_t *value)
{
    const struct q9_bt_native_runtime *runtime = context;
    return runtime->config.passkey(runtime->config.key_context, value);
}

static int host_start(void *context)
{
    struct q9_bt_native_runtime *runtime = context;
    int result = q9_bt_nimble_host_prepare();
    if (result) return result;
    const uint32_t state = lock(runtime);
    runtime->usb_requested = 1;
    unlock(runtime, state);
    return 0;
}

static int host_poll(void *context)
{
    struct q9_bt_native_runtime *runtime = context;
    const uint32_t state = lock(runtime);
    const int usb = runtime->usb_status;
    unlock(runtime, state);
    if (usb <= 0) return usb;
    if (!runtime->host.running) {
        int result = q9_bt_nimble_host_start(&runtime->host);
        if (result) return result;
    }
    return q9_bt_nimble_host_poll(&runtime->host);
}

static int host_stop(void *context)
{
    struct q9_bt_native_runtime *runtime = context;
    int result = q9_bt_nimble_host_stop(&runtime->host);
    if (result) return result;
    const uint32_t state = lock(runtime);
    runtime->usb_requested = 0;
    int active = runtime->usb_bound || runtime->usb_busy;
    if (!active) runtime->usb_status = 0;
    unlock(runtime, state);
    return active;
}

int q9_bt_native_runtime_init(struct q9_bt_native_runtime *runtime, const struct q9_bt_native_config *config)
{
    if (!runtime || !config || !config->usb.entry || !config->open_key ||
        !config->close_key || !config->passkey) return -Q9_ERR_PARAM;
    *runtime = (struct q9_bt_native_runtime){.config = *config};
    const struct q9_bt_nimble_platform platform = {
        .context = runtime, .input = config->input, .journal = config->journal, .address_type = 0,
        .open_key = open_key, .close_key = close_key, .passkey = passkey,
        .start_host = host_start, .poll_host = host_poll, .stop_host = host_stop,
        .lock = lock, .unlock = unlock
    };
    if (q9_bt_nimble_device_init(&runtime->device, &platform)) return -Q9_ERR_PARAM;
    return q9_nimble_runtime_start(&config->scheduler) ? -Q9_ERR_NOTRDY : 0;
}

int q9_bt_native_runtime_control(struct q9_bt_native_runtime *runtime, unsigned operation, unsigned argument)
{
    return q9_bt_nimble_device_control(&runtime->device, operation, argument);
}

void q9_bt_native_host_step(struct q9_bt_native_runtime *runtime)
{
    const struct q9_nimble_runtime *scheduler = &runtime->config.scheduler;
    q9_bt_nimble_device_step(&runtime->device, scheduler->millis(scheduler->context));
}

void q9_bt_native_usb_step(struct q9_bt_native_runtime *runtime)
{
    uint32_t state = lock(runtime);
    const int requested = runtime->usb_requested, bound = runtime->usb_bound;
    int next_bound = bound, status = runtime->usb_status;
    if (!requested && !bound) {
        runtime->usb_status = 0;
        unlock(runtime, state);
        return;
    }
    runtime->usb_busy = 1;
    unlock(runtime, state);
    if (!requested) {
        q9_bt_nimble_usb_stop(&runtime->usb);
        next_bound = status = 0;
    } else if (status >= 0) {
        if (!bound) {
            if (q9_bt_nimble_usb_start(&runtime->usb, runtime->config.usb, lock, unlock, runtime))
                status = -Q9_ERR_NOTRDY;
            else next_bound = 1;
        }
        if (next_bound) {
            status = q9_bt_nimble_usb_poll(&runtime->usb);
            if (status < 0) status = -Q9_ERR_NOTRDY;
        }
    }
    state = lock(runtime);
    runtime->usb_bound = next_bound;
    runtime->usb_status = status;
    runtime->usb_busy = 0;
    unlock(runtime, state);
}
