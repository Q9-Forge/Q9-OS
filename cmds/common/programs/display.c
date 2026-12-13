/* Raw I$Write preserves binary parameters including NUL and carriage return. */
#include <programs/user.h>
static int digit(unsigned char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
int q9a_program(const char *args)
{
    unsigned char bytes[256];
    unsigned n = 0;
    while (*args && *args != 13) {
        if (*args == ' ' || *args == '\t') {
            args++;
            continue;
        }
        if (*args == '$')
            args++;
        int a = digit(*args);
        if (a < 0 || n == sizeof(bytes))
            return 1;
        args++;
        int b = digit(*args);
        if (b >= 0) {
            a = 16 * a + b;
            args++;
        }
        bytes[n++] = a;
    }
    if (!n) {
        put("Usage: display hex [hex ...]\r\n");
        return 1;
    }
    return call3(Q9A_I_WRITE, 1, (uintptr_t)bytes, n).value == n ? 0 : 1;
}
