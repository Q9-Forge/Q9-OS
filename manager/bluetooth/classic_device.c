#include "classic_device.h"
#include "q9errno.h"

static int start_protocol(void *context, struct q9_bt_bonds *bonds, uint32_t now)
{
    struct q9_bt_classic_device *device = context;
    if (q9_bt_classic_init(&device->classic, device->input, bonds, &device->host)) return -1;
    if (q9_bt_restore(&device->classic.service, now) >= 0) return 0;
    q9_bt_classic_stop(&device->classic);
    return -1;
}

static int poll_protocol(void *context, uint32_t now)
{
    struct q9_bt_classic_device *device = context;
    q9_bt_poll(&device->classic.service, now);
    return 0;
}

static void stop_protocol(void *context)
{
    struct q9_bt_classic_device *device = context;
    q9_bt_classic_stop(&device->classic);
}

int q9_bt_classic_device_init(struct q9_bt_classic_device *device,
                              const struct q9_bt_device_platform *platform,
                              const struct q9_bt_classic_host *host, struct q9_hid_input *input)
{
    if (!device || !platform || !host || !input || !host->connect || !host->secure ||
        !host->answer || !host->open_boot_hid || !host->disconnect) return -Q9_ERR_PARAM;
    *device = (struct q9_bt_classic_device){.host = *host, .input = input};
    volatile struct q9_bt_device_platform binding = *platform;
    binding.protocol = device;
    binding.start_protocol = start_protocol;
    binding.poll_protocol = poll_protocol;
    binding.stop_protocol = stop_protocol;
    const struct q9_bt_device_platform common = binding;
    return q9_bt_device_runtime_init(&device->runtime, &common);
}
