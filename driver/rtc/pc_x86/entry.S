#include "module_header.inc"
#include "q9k_rtc.h"
    Q9X_MODHDR 0x0c, 1, 0xa0, 0, 1, 0, 0
mod_name:
    .asciz "rtcpc"
    .balign 4
    .long Q9X_RTC_SIGNATURE
mod_entry:
    jmp rtcpc
mod_end:
