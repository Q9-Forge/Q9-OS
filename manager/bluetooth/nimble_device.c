#include "nimble_device.h"
#include "q9errno.h"

static int start_protocol(void *context, struct q9_bt_bonds *bonds, uint32_t now)
{
    struct q9_bt_nimble_device *device = context;
    const struct q9_bt_nimble_platform *platform = &device->platform;
    return q9_bt_nimble_worker_start(&device->worker, platform->input, bonds, platform->address_type,
                                     platform->passkey, platform->context, now);
}

static int poll_protocol(void *context, uint32_t now)
{
    struct q9_bt_nimble_device *device = context;
    return q9_bt_nimble_worker_poll(&device->worker, now);
}

static void stop_protocol(void *context)
{
    struct q9_bt_nimble_device *device = context;
    q9_bt_stop(&device->worker.service);
}

int q9_bt_nimble_device_init(struct q9_bt_nimble_device *device, const struct q9_bt_nimble_platform *platform)
{
    if (!device || !platform || !platform->input || !platform->passkey) return -Q9_ERR_PARAM;
    *device = (struct q9_bt_nimble_device){.platform = *platform};
    volatile struct q9_bt_device_platform binding;
    binding.context = platform->context;
    binding.protocol = device;
    binding.journal = platform->journal;
    binding.open_key = platform->open_key;
    binding.close_key = platform->close_key;
    binding.start_host = platform->start_host;
    binding.poll_host = platform->poll_host;
    binding.stop_host = platform->stop_host;
    binding.start_protocol = start_protocol;
    binding.poll_protocol = poll_protocol;
    binding.stop_protocol = stop_protocol;
    binding.lock = platform->lock;
    binding.unlock = platform->unlock;
    const struct q9_bt_device_platform common = binding;
    return q9_bt_device_runtime_init(&device->runtime, &common);
}

int q9_bt_nimble_device_control(struct q9_bt_nimble_device *device, unsigned operation, unsigned argument)
{
    return q9_bt_device_runtime_control(&device->runtime, operation, argument);
}

void q9_bt_nimble_device_step(struct q9_bt_nimble_device *device, uint32_t now)
{
    q9_bt_device_runtime_step(&device->runtime, now);
    if (!device->runtime.host_started && !device->runtime.worker_started)
        device->worker = (struct q9_bt_nimble_worker){0};
}
