/* Inspect the shared WINMAN pool, even from a serial shell. */
#include "user.h"
static void hex_byte(unsigned value)
{
    const char *hex = "0123456789ABCDEF";
    char s[3] = {hex[(value >> 4) & 15], hex[value & 15], 0};
    put(s);
}
static void field(unsigned value, unsigned width)
{
    unsigned digits = 1;
    for (unsigned n = value; n >= 10; n /= 10)
        ++digits;
    while (digits++ < width)
        put(" ");
    number(value);
}
int q9a_program(const char *args)
{
    (void)args;
    struct q9a_gp_list list;
    int fd = call(Q9A_I_OPEN, (uintptr_t)"/term", 1).value;
    if (fd < 0)
        return -fd;
    int rc = call4(Q9A_I_GETSTT, fd, Q9A_SS_GPLIST, (uintptr_t)&list, sizeof list).value;
    call(Q9A_I_CLOSE, fd, 0);
    if (rc < 0) {
        put("gplist: WINMAN unavailable\r\n");
        return -rc;
    }
    put("Grp Buf Type       Size    Bytes\r\n");
    for (unsigned i = Q9A_GP_SLOTS; i; i--) {
        const struct q9a_gp_info *b = &list.slots[i - 1];
        if (!b->capacity)
            continue;
        hex_byte(b->key >> 8); put("  "); hex_byte(b->key);
        put(b->loading ? "  Loading  " : b->format == 0x86 ? "  Cursor   " :
            b->format == 0x87 ? "  Text     " : b->format == 0x88 ? "  Pixels   " :
            b->format ? "  Font     " : "  Reserved ");
        field(b->width, 3); put("x"); field(b->height, 2);
        field(b->capacity, 9); put("\r\n");
    }
    number(list.used); put(" used, "); number(list.total - list.used); put(" free\r\n");
    return 0;
}
