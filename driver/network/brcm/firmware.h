#pragma once
#include "chip.h"
#include "q9wifi.h"
#include "q9firmware.h"
struct brcm_boot {
    struct q9_sd *host;
    uint32_t window,arm,ram,ramctl,sdio,d11,bytes,mail,detail;
    const char *stage;
    unsigned sequence,drain;
    char version[40];
    unsigned clm;
    uint8_t mac[6],link,keyed,joining;
    uint32_t auth_status,join_status;
};
int brcm_start(struct brcm_boot *,const struct q9_firmware_source *);
unsigned brcm_nvram(uint8_t *,unsigned,unsigned);
int brcm_control(struct brcm_boot *,const struct q9_firmware_source *);
int brcm_join(struct brcm_boot *,struct q9_wifi_join *);
int brcm_send(struct brcm_boot *,const uint8_t *,unsigned);
int brcm_receive(struct brcm_boot *,uint8_t *,unsigned);
