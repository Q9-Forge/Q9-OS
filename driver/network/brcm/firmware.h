#pragma once
#include "chip.h"
#include "q9wifi.h"
#include "q9firmware.h"
struct brcm_scan;
struct brcm_boot {
    struct q9_sd *host;
#ifdef Q9_HOST_WPA
    struct q9_wpa *supplicant;
#endif
    uint32_t base,cr4;
    uint32_t window,arm,ram,ramctl,sdio,d11,bytes,mail,detail;
    const char *stage;
    unsigned sequence,drain;
    char version[40];
    unsigned clm;
    uint8_t mac[6],link,keyed,joining,prepared;
    uint8_t target[6]; /* access point for the next join, zero for any */
    uint32_t auth_status,join_status,join_started;
    unsigned fw_size,nv_size,uploaded;
    struct brcm_scan *survey; /* search beside the association, or NULL */
};
#define BRCM_43456_ID 0x15294345U
#define BRCM_43456_SCRATCH (640U*1024)
/* The caller owns the firmware scratch area through the last step.
 * No caller addresses are retained across requests. */
enum { BRCM_PENDING = 1 };
int brcm_start_begin(struct brcm_boot *,const struct q9_firmware_source *,uint32_t);
int brcm_start_step(struct brcm_boot *,const struct q9_firmware_source *);
int brcm_join_begin(struct brcm_boot *,struct q9_wifi_join *);
int brcm_join_poll(struct brcm_boot *);
int brcm_start_chip(struct brcm_boot *,const struct q9_firmware_source *,uint32_t);
int brcm_start(struct brcm_boot *,const struct q9_firmware_source *);
unsigned brcm_nvram(uint8_t *,unsigned,unsigned);
int brcm_control(struct brcm_boot *,const struct q9_firmware_source *);
int brcm_prepare_station(struct brcm_boot *);
int brcm_join_profile(struct brcm_boot *,struct q9_wifi_join *,uint8_t *);
int brcm_join(struct brcm_boot *,struct q9_wifi_join *);
/* Drop the association. The firmware and its event stream stay up. */
int brcm_leave(struct brcm_boot *);
int brcm_send(struct brcm_boot *,const uint8_t *,unsigned);
int brcm_receive(struct brcm_boot *,uint8_t *,unsigned);
