// PC-compatible CMOS RTC. Called at boot and by Q$Stime, never per tick.
#include "q9k_rtc.h"
#include "q9errno.h"

enum { SEC = 0, MINUTE = 2, HOUR = 4, WEEKDAY = 6, DAY, MONTH, YEAR,
       REGA, REGB, REGC, REGD };
enum { H24 = 2, BINARY = 4, SET = 128, UIP = 128, VALID = 128 };

#ifndef RTCPC_TEST
static inline void out(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0,%1" :: "a"(value), "Nd"(port) : "memory");
}

static uint8_t get(unsigned reg)
{
    uint8_t value;
    out(0x70, reg);
    __asm__ volatile("inb $0x71,%0" : "=a"(value) :: "memory");
    return value;
}

static void put(unsigned reg, uint8_t value)
{
    out(0x70, reg);
    out(0x71, value);
}
#endif

static unsigned leap(unsigned year)
{
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

static unsigned month_days(unsigned year, unsigned month)
{
    if (month == 2) return 28 + leap(year);
    return 30 + ((month < 8 ? month : month + 1) & 1);
}

static unsigned decode(unsigned value, unsigned mode)
{
    if (mode & BINARY) return value;
    if ((value & 15) > 9 || (value >> 4) > 9) return 256;
    return (value >> 4) * 10 + (value & 15);
}

static uint8_t encode(unsigned value, unsigned mode)
{
    return mode & BINARY ? value : ((value / 10) << 4) | (value % 10);
}

// The same 1970-2069 window as setime. Leave vendor CMOS bytes alone.
static uint32_t read_clock(uint32_t *seconds)
{
    for (unsigned retry = 0; retry < 4096; ++retry) {
        if (get(REGA) & UIP) continue;
        unsigned mode = get(REGB);
        if (mode & SET) return Q9_ERR_NOCLK;
        unsigned sec = get(SEC), minute = get(MINUTE), hour = get(HOUR);
        unsigned day = get(DAY), month = get(MONTH), year = get(YEAR);
        if ((get(REGA) & UIP) || get(SEC) != sec || get(REGB) != mode) continue;
        sec = decode(sec, mode);
        minute = decode(minute, mode);
        if (mode & H24) {
            hour = decode(hour, mode);
        } else {
            unsigned h = decode(hour & 127, mode);
            if (!h || h > 12) return Q9_ERR_NOCLK;
            hour = h % 12 + (hour & 128 ? 12 : 0);
        }
        day = decode(day, mode);
        month = decode(month, mode);
        year = decode(year, mode);
        if (year > 99 || month < 1 || month > 12 || sec > 59 ||
            minute > 59 || hour > 23) return Q9_ERR_NOCLK;
        year += year < 70 ? 2000 : 1900;
        if (!day || day > month_days(year, month)) return Q9_ERR_NOCLK;
        unsigned days = day - 1;
        for (unsigned y = 1970; y < year; ++y) days += 365 + leap(y);
        for (unsigned m = 1; m < month; ++m) days += month_days(year, m);
        *seconds = days * 86400 + hour * 3600 + minute * 60 + sec;
        return Q9_ERR_OK;
    }
    return Q9_ERR_NOCLK;
}

static uint32_t write_clock(uint32_t seconds)
{
    unsigned days = seconds / 86400, hour = seconds / 3600 % 24;
    unsigned weekday = (days + 4) % 7 + 1;
    unsigned year = 1970, month = 1;
    while (days >= 365 + leap(year)) {
        days -= 365 + leap(year);
        ++year;
    }
    if (year >= 2070) return Q9_ERR_PARAM;
    while (days >= month_days(year, month)) {
        days -= month_days(year, month);
        ++month;
    }
    for (unsigned retry = 0; retry < 4096; ++retry) {
        if (get(REGA) & UIP) continue;
        unsigned mode = get(REGB);
        if (mode & SET) return Q9_ERR_NOCLK;
        put(REGB, mode | SET);
        put(YEAR, encode(year % 100, mode));
        put(MONTH, encode(month, mode));
        put(DAY, encode(days + 1, mode));
        put(WEEKDAY, encode(weekday, mode));
        put(HOUR, mode & H24 ? encode(hour, mode)
            : encode((hour + 11) % 12 + 1, mode) | (hour >= 12 ? 128 : 0));
        put(MINUTE, encode(seconds / 60 % 60, mode));
        put(SEC, encode(seconds % 60, mode));
        put(REGB, mode);
        uint32_t check;
        return read_clock(&check) == Q9_ERR_OK && (check == seconds || check == seconds + 1)
            ? Q9_ERR_OK : Q9_ERR_NOCLK;
    }
    return Q9_ERR_NOCLK;
}

uint32_t rtcpc(uint32_t operation, uint32_t *seconds)
{
    if (!seconds) return Q9_ERR_PARAM;
    if (!(get(REGD) & VALID)) return Q9_ERR_NOCLK;
    if (operation == Q9X_RTC_READ) return read_clock(seconds);
    if (operation == Q9X_RTC_WRITE) return write_clock(*seconds);
    return Q9_ERR_PARAM;
}
