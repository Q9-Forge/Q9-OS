#include <assert.h>
#include <stdio.h>
#include "../../../../../driver/system/pi400/arm_clock.h"

static uint32_t maximum, requested;
static unsigned calls, fault;

static int mailbox(volatile uint32_t *m)
{
    assert(((uintptr_t)m & 15) == 0 && m[1] == 0 && m[5] == 3);
    if (++calls == 1) {
        assert(m[0] == 32 && m[2] == 0x30004 && m[3] == 8 && m[4] == 4);
        assert(!m[6] && !m[7]);
        m[1] = fault == 2 ? 0x80000001 : 0x80000000;
        if (fault == 3) m[2] = 0;
        m[4] = fault == 4 ? 0x80000004 : 0x80000008;
        if (fault == 5) m[5] = 4;
        m[6] = maximum;
        return fault != 1;
    }
    assert(calls == 2 && m[0] == 36 && m[2] == 0x38002);
    assert(m[3] == 12 && m[4] == 12 && !m[7] && !m[8]);
    requested = m[6];
    return 0; /* Even a refused request must not stall boot or trigger retries. */
}

static void check(uint32_t limit, uint32_t expected)
{
    maximum = limit;
    requested = calls = 0;
    q9_pi_request_arm_clock(mailbox);
    assert(requested == expected && calls == (expected ? 2U : 1U));
}

int main(void)
{
    check(0, 0);
    check(1500000000, 1500000000);
    check(1800000000, 1800000000);
    check(2100000000, 1800000000);
    for (fault = 1; fault <= 5; ++fault)
        check(1800000000, 0);
    puts("PASS Pi 400 ARM clock request, firmware limits and rejected replies");
}
