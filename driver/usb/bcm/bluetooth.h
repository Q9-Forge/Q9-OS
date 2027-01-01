#ifndef Q9_PI_USB_BLUETOOTH_H
#define Q9_PI_USB_BLUETOOTH_H

#include "../../bluetooth/usb_hci.h"

/* Driver-private binding. Serialize with the TinyUSB host task.
 * An unplug invalidates the current controller and all outstanding packets. */
void q9_pi_bt_usb_stopped(void);
int q9_pi_bt_usb_control(uintptr_t operation, uintptr_t argument);

#endif
