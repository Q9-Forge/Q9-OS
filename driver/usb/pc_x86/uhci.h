#ifndef Q9_PC_UHCI_H
#define Q9_PC_UHCI_H
#include "../host/usb.h"

/* The PC binding supplies the same calibrated clock as its xHCI path. */
int q9_pc_uhci_start(struct q9_usb_controller *, uint32_t (*)(void *),
                     void (*)(void *, unsigned));
int q9_pc_uhci_stop(void);
#endif
