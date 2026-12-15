#pragma once
#define USB_OTG_GLOBAL_BASE 0x20980000UL
#define USB_IRQn 9
extern volatile unsigned zero_usb_poll_only;
#define Q9_USB_HOST_POLL_REQUIRED zero_usb_poll_only
/* The Zero uses a polled HID task. Keep the UTMI PHY but negotiate
 * full speed so low-speed keyboards need no high-speed split schedule. */
#define Q9_USB_HOST_SPEED TUSB_SPEED_FULL
#define Q9_USB_MCU OPT_MCU_BCM2835
#define Q9_USB_PRODUCT "Q9 Pi Zero"
#define Q9_USB_SERIAL "Q9ZERO"
