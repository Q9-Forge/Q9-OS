#ifndef Q9_BT_CLASSIC_DEVICE_H
#define Q9_BT_CLASSIC_DEVICE_H

#include "classic.h"
#include "device.h"

struct q9_bt_classic_device {
    struct q9_bt_device_runtime runtime;
    struct q9_bt_classic classic;
    struct q9_bt_classic_host host;
    struct q9_hid_input *input;
};

/* Platform startup binds the Classic host, shared console input, and the
 * protected Classic journal. The platform owns the host worker schedule. */
int q9_bt_classic_device_init(struct q9_bt_classic_device *, const struct q9_bt_device_platform *,
                              const struct q9_bt_classic_host *, struct q9_hid_input *);

#endif
