#pragma once
#include <stdint.h>
/* One ordered upload per device. Board drivers own the firmware layout. */
#define Q9_SS_WIFI_CHUNK 0x7311U
struct q9_wifi_chunk { uint32_t offset,length; uint8_t bytes[504]; };
#define Q9_43456_BASE "SYS/WIFI/brcmfmac43456-sdio."
#define Q9_43456_FW Q9_43456_BASE "bin"
#define Q9_43456_NV Q9_43456_BASE "txt"
#define Q9_43456_CLM Q9_43456_BASE "clm_blob"
enum { Q9_43456_FW_SIZE=593869, Q9_43456_NV_SIZE=2053, Q9_43456_CLM_SIZE=7163 };
