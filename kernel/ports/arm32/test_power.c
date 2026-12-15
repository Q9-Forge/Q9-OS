#include <assert.h>
#include <stdio.h>
#include "usb_power.h"
int main(void)
{
    uint32_t reply[] = {32, 0x80000000U, 0x28001, 8, 0x80000008U, 3, 1, 0};
    uint32_t request[] = {32, 0, 0x28001, 8, 8, 3, 3, 0};
    assert(zero_usb_reply(request) == ZERO_USB_TAG);
    assert(zero_mailbox_match(0x40010008, 0xc0010008));
    assert(!zero_mailbox_match(0xc0010008, 0x40010028));
    assert(zero_usb_reply(reply) == ZERO_USB_OK);
    reply[6] = 0;
    assert(zero_usb_reply(reply) == ZERO_USB_OFF);
    reply[6] = 3;
    assert(zero_usb_reply(reply) == ZERO_USB_OFF);
    reply[5] = 1;
    reply[6] = 1;
    assert(zero_usb_reply(reply) == ZERO_USB_TAG);
    reply[5] = 3;
    reply[4] = 8;
    assert(zero_usb_reply(reply) == ZERO_USB_TAG);
    assert(zero_mailbox_match(0xc0010008, 0x00010008));
    assert(!zero_mailbox_match(0xc0010009, 0x00010008));
    assert(!zero_mailbox_match(0xc0010018, 0x00010008));
    puts("BCM2835 USB power reply checks passed");
}
