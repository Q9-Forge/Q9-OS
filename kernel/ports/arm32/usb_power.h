#pragma once
#include <stdint.h>

enum zero_usb_result {
    ZERO_USB_OK, ZERO_USB_SEND, ZERO_USB_REPLY, ZERO_USB_TAG,
    ZERO_USB_OFF, ZERO_USB_CORE, ZERO_USB_INIT, ZERO_USB_UNMATCHED
};

/* Set power state echoes the device in word 5 and returns its state in 6. */
static inline unsigned zero_usb_reply(const volatile uint32_t *reply)
{
    if (reply[1] != 0x80000000U || reply[2] != 0x28001U ||
        reply[4] != 0x80000008U || reply[5] != 3U) return ZERO_USB_TAG;
    return (reply[6] & 3U) == 1U ? ZERO_USB_OK : ZERO_USB_OFF;
}

static inline int zero_mailbox_match(uint32_t reply, uint32_t token)
{
    /* Ignore the VC RAM alias only. The address and channel must match. */
    return !((reply ^ token) & 0x3fffffffU);
}
