// Host tests using simulated CMOS registers. No access to the host RTC.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

static uint8_t registers[128];
static unsigned busy, rollover, writes;

static uint8_t get(unsigned reg)
{
    if (reg == 10 && busy) {
        --busy;
        return 0x80;
    }
    if (reg == 0 && rollover && --rollover == 0) {
        registers[0] = 0;
        ++registers[2];
    }
    return registers[reg];
}

static void put(unsigned reg, uint8_t value)
{
    assert(reg == 11 || (registers[11] & 0x80));
    assert(reg == 0 || reg == 2 || reg == 4 || (reg >= 6 && reg <= 9) || reg == 11);
    registers[reg] = value;
    ++writes;
}

#define RTCPC_TEST
#include "rtcpc.c"

int main(void)
{
    uint32_t value = 0, result;
    assert(rtcpc(Q9X_RTC_READ, &result) == Q9_ERR_NOCLK);
    assert(rtcpc(Q9X_RTC_WRITE, &value) == Q9_ERR_NOCLK);
    registers[REGD] = VALID;
    busy = 4096;
    assert(rtcpc(Q9X_RTC_WRITE, &value) == Q9_ERR_NOCLK);
    assert(!writes);
    // Every day in the two-digit year window, including each leap day.
    for (unsigned mode = 0; mode < 8; mode += 2) {
        registers[REGB] = mode | 0x10;
        for (unsigned day = 0; day < 36525; ++day) {
            value = day * 86400 + (day % 24) * 3600 + 59;
            time_t t = value;
            struct tm *cal = gmtime(&t);
            assert(rtcpc(Q9X_RTC_WRITE, &value) == 0);
            assert(registers[REGB] == (mode | 0x10));
            assert(decode(registers[DAY], mode) == (unsigned)cal->tm_mday);
            assert(decode(registers[MONTH], mode) == (unsigned)cal->tm_mon + 1);
            assert(decode(registers[YEAR], mode) == (unsigned)cal->tm_year % 100);
            assert(decode(registers[WEEKDAY], mode) == (unsigned)cal->tm_wday + 1);
            assert(rtcpc(Q9X_RTC_READ, &result) == 0 && result == value);
        }
    }
    value = 36525U * 86400;
    assert(rtcpc(Q9X_RTC_WRITE, &value) == Q9_ERR_PARAM);
    registers[REGB] = 0;
    value = 59;
    assert(!rtcpc(Q9X_RTC_WRITE, &value) && registers[HOUR] == 0x12);
    rollover = 2;
    assert(!rtcpc(Q9X_RTC_READ, &result) && result == 60);
    value = 12 * 3600;
    assert(!rtcpc(Q9X_RTC_WRITE, &value) && registers[HOUR] == 0x92);
    registers[MONTH] = 2;
    registers[DAY] = 0x29;
    assert(rtcpc(Q9X_RTC_READ, &result) == Q9_ERR_NOCLK);
    registers[DAY] = 0x1a;
    assert(rtcpc(Q9X_RTC_READ, &result) == Q9_ERR_NOCLK);
    registers[REGB] = SET;
    assert(rtcpc(Q9X_RTC_WRITE, &value) == Q9_ERR_NOCLK);
    puts("PASS RTC: 146100 daily round trips, modes, rollover, invalid date, busy and battery");
}
