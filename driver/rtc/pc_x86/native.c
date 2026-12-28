/* Native ABI adapter for the same UTC CMOS implementation as i386. */
#include "system.h"
#include "q9k_rtc.h"

extern uint32_t rtcpc(uint32_t, uint32_t *);

static uint32_t read_seconds(void)
{
    uint32_t seconds = 0;
    /* Native RTC callbacks have no error channel. A missing or invalid
       battery must not prevent boot or invent a valid calendar date. */
    return rtcpc(Q9X_RTC_READ, &seconds) ? 0 : seconds;
}

static void write_seconds(uint32_t seconds)
{
    (void)rtcpc(Q9X_RTC_WRITE, &seconds);
}

int q9a_rtc_start(struct q9a_rtc_ops *ops)
{
    if (!ops) return -1;
    ops->abi = Q9A_RTC_ABI;
    ops->read = read_seconds;
    ops->write = write_seconds;
    return 0;
}
