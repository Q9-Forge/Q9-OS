/* Draft native privileged ticker-module interface; independent of the user syscall ABI. */
#ifndef Q9A_SYSTEM_H
#define Q9A_SYSTEM_H
#include <stdint.h>
#define Q9A_TICKER_ABI 1U
struct q9a_ticker_ops {
    uint32_t abi, interrupt_id;
    uint64_t period; /* physical counter units per kernel tick */
    uint32_t (*acknowledge)(void);
    void (*complete)(uint32_t token);
    void (*arm)(uint64_t deadline);
    void (*stop)(void);
};
/* Module entry: initialize hardware and return its operations, but do not unmask IRQs. */
typedef int (*q9a_ticker_init)(uint32_t hz, struct q9a_ticker_ops *ops);
#define Q9A_RTC_ABI 1U
struct q9a_rtc_ops {
    uint32_t abi;
    uint32_t (*read)(void);
    void (*write)(uint32_t seconds);
};
typedef int (*q9a_rtc_init)(struct q9a_rtc_ops *ops);
#endif
