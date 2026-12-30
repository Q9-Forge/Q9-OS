#pragma once
#include <stdint.h>
#define BRCM_SCAN_COUNT 32
#define BRCM_ESCAN_EVENT 69
struct brcm_ap {
    uint8_t bssid[6],ssid[32],length,channel,security; /* Q9_WIFI_ flags */
    int rssi;
};
struct brcm_scan {
    struct brcm_ap ap[BRCM_SCAN_COUNT];
    unsigned count,overflow,complete,events;
    uint32_t status, started;
    uint16_t sync;
};
struct brcm_boot;
int brcm_scan_event(struct brcm_scan *,const uint8_t *,unsigned);
/* Begin once, then poll bounded batches until complete or timed out. */
enum { BRCM_SCAN_PENDING = 1 };
int brcm_scan_begin(struct brcm_boot *,struct brcm_scan *);
int brcm_scan_poll(struct brcm_boot *,struct brcm_scan *);
/* The same search beside a running association. Its results arrive between the
 * data frames, so whoever receives them passes them on. Keep the record until
 * the poll returns something else than pending. */
enum { BRCM_SURVEY_LIMIT = 15000 };
int brcm_survey_begin(struct brcm_boot *,struct brcm_scan *);
int brcm_survey_poll(struct brcm_boot *,struct brcm_scan *);
int brcm_passive_scan(struct brcm_boot *,struct brcm_scan *);
int brcm_scan_contains(const struct brcm_scan *,const uint8_t *,unsigned);
/* Strongest access point that announces this name, or NULL. */
const struct brcm_ap *brcm_scan_best(const struct brcm_scan *,const uint8_t *,unsigned);
