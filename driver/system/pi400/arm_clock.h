/* Pi 400 firmware properties. Q9 has no cpufreq governor to take over
 * when the firmware's temporary startup boost ends. */
#ifndef Q9_PI400_ARM_CLOCK_H
#define Q9_PI400_ARM_CLOCK_H
#include <stdint.h>

static inline void q9_pi_request_arm_clock(int (*property)(volatile uint32_t *))
{
    enum { ARM_CLOCK = 3, GET_MAX = 0x30004, SET_RATE = 0x38002 };
    const uint32_t rated = 1800000000U;
    volatile uint32_t max[8] __attribute__((aligned(16))) =
        {sizeof max, 0, GET_MAX, 8, 4, ARM_CLOCK, 0, 0};
    if (!property(max) || max[1] != 0x80000000 || max[2] != GET_MAX ||
        max[4] != 0x80000008 || max[5] != ARM_CLOCK || !max[6])
        return;

    /* Make one request even during initial boost. Firmware can clamp or
     * reject it. Never force turbo or override thermal and voltage limits. */
    uint32_t hz = max[6] < rated ? max[6] : rated;
    volatile uint32_t set[9] __attribute__((aligned(16))) =
        {sizeof set, 0, SET_RATE, 12, 12, ARM_CLOCK, hz, 0, 0};
    (void)property(set);
}
#endif
