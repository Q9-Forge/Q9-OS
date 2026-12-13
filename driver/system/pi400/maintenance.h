#ifndef Q9_MAINTENANCE_H
#define Q9_MAINTENANCE_H
#include "../../../include/q9driver.h"
int q9_pi_usb_ready(void);
void q9_pi_usb_update_poll(void);
void q9_pi_usb_quiet(int);
int q9_pi_keyboard_getchar(void);
int q9_pi_keyboard_stop(void);
uint32_t q9_pi_millis(void);
int q9_pi_cdc_connected(void);
unsigned q9_pi_cdc_available(void);
unsigned q9_pi_cdc_read(void *,unsigned);
unsigned q9_pi_cdc_write_available(void);
void q9_pi_cdc_write_char(unsigned char);
void q9_pi_cdc_write_flush(void);
void q9_pi_cdc_read_flush(void);
void q9_pi_cdc_stop(void);
int q9_pi_usb_status(void);
void q9_pi_usb_reconnect(void);
#endif
