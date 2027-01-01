/* Synthetic storage encoding for tests only. Never use with real bond keys. */
#ifndef Q9_BT_TEST_FIXTURE_H
#define Q9_BT_TEST_FIXTURE_H
#include "../bonds.h"

static uint8_t fixture_check(const uint8_t *data, size_t length)
{
    unsigned check = 0x96;
    for (size_t i = 0; i < length; ++i) check = (check * 33) ^ data[i];
    return (uint8_t)check;
}

static int fixture_seal(void *unused, const uint8_t *data, size_t length,
                        uint8_t *out, size_t capacity)
{
    (void)unused;
    if (length >= capacity) return -1;
    for (size_t i = 0; i < length; ++i) out[i] = data[i] ^ 0xa5;
    out[length] = fixture_check(data, length);
    return (int)length + 1;
}

static int fixture_unseal(void *unused, const uint8_t *data, size_t length,
                          uint8_t *out, size_t capacity)
{
    (void)unused;
    if (!length || length - 1 > capacity) return -1;
    --length;
    for (size_t i = 0; i < length; ++i) out[i] = data[i] ^ 0xa5;
    return data[length] == fixture_check(out, length) ? (int)length : -1;
}
#endif
