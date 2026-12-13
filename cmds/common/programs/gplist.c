/* Inspect the shared WINMAN buffers, even from a serial shell. */
#include <programs/user.h>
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
    list.cursor = 0;
    unsigned count = 0;
    int fd = call(Q9A_I_OPEN, (uintptr_t)"/term", 1).value;
    if (fd < 0)
        return -fd;
    put("Grp Buf Type       Size    Bytes\r\n");
    do {
        int rc = call4(Q9A_I_GETSTT, fd, Q9A_SS_GPLIST, (uintptr_t)&list, sizeof list).value;
        if (rc < 0) {
            call(Q9A_I_CLOSE, fd, 0);
            put("gplist: WINMAN unavailable\r\n");
            return -rc;
        }
        count += list.count;
        for (unsigned i = 0; i < list.count; ++i) {
            const struct q9a_gp_info *b = &list.slots[i];
            hex_byte(b->key >> 8); put("  "); hex_byte(b->key);
            put(b->loading ? "  Loading  " : b->format == 0x86 ? "  Cursor   " :
                b->format == 0x87 ? "  Text     " : b->format == 0x88 ? "  Pixels   " :
                b->format == 8 ? "  Packed   " : b->format ? "  Font     " : "  Reserved ");
            field(b->width, 3); put("x"); field(b->height, 2);
            field(b->capacity, 9); put("\r\n");
        }
    } while (list.cursor);
    call(Q9A_I_CLOSE, fd, 0);
    number(list.used); put(" used, "); number(count); put(" buffers\r\n");
    return 0;
}
