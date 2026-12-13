// Optional init-selected system module. Time is unsigned UTC seconds since
// 1970. Only the platform module accesses the clock hardware.
#ifndef Q9K_RTC_H
#define Q9K_RTC_H

#define Q9X_RTC_SIGNATURE 0x31435452 /* RTC1 immediately before module entry */
#define Q9X_RTC_READ  0
#define Q9X_RTC_WRITE 1

#ifndef __ASSEMBLER__
#include <stdint.h>
typedef uint32_t (*Q9X_RtcEntry)(uint32_t operation, uint32_t *seconds);
#endif
#endif
