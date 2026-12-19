/* Maximum line: "Error #65535:65535" followed by CR. */
#ifndef Q9_PERR_H
#define Q9_PERR_H
#include <stdint.h>
#define Q9_PERR_MAX 19
static inline unsigned q9_error_digits(char *out, unsigned value)
{
    unsigned length = value >= 10000 ? 5 : value >= 1000 ? 4 : 3;
    for (unsigned i = length; i; --i) {
        out[i-1] = (char)('0' + value % 10);
        value /= 10;
    }
    return length;
}
static inline unsigned q9_error_line(char out[Q9_PERR_MAX], uint32_t error)
{
    const char prefix[] = "Error #";
    unsigned n = 0;
    while (prefix[n]) { out[n] = prefix[n]; ++n; }
    n += q9_error_digits(out+n, error >> 16);
    out[n++] = ':';
    n += q9_error_digits(out+n, error & 0xffffU);
    out[n++] = 13;
    return n;
}
#endif
