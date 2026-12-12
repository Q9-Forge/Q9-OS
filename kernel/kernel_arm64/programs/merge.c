/* Concatenate binary files without line editing or terminator translation. */
#include "user.h"
static unsigned char data[2048];
int q9a_program(const char *args)
{
    unsigned files = 0;
    for (;;) {
        while (*args == ' ' || *args == '\t')
            ++args;
        if (!*args || *args == '\r' || *args == '\n')
            return files ? 0 : 1;
        char name[256];
        unsigned len = 0;
        while ((unsigned char)*args > 32) {
            if (len == sizeof(name) - 1)
                return 1;
            name[len++] = *args++;
        }
        if (!len)
            return 1;
        name[len] = 0;
        int fd = call(Q9A_I_OPEN, (uintptr_t)name, 1).value;
        if (fd < 0)
            return -fd;
        int error = 0;
        while (!error) {
            int n = call3(Q9A_I_READ, fd, (uintptr_t)data, sizeof(data)).value;
            if (!n || n == -211)
                break;
            if (n < 0) {
                error = -n;
                break;
            }
            for (int pos = 0; pos < n;) {
                int sent = call3(Q9A_I_WRITE, 1, (uintptr_t)(data + pos), n - pos).value;
                if (sent <= 0) {
                    error = sent ? -sent : 1;
                    break;
                }
                pos += sent;
            }
        }
        call(Q9A_I_CLOSE, fd, 0);
        if (error)
            return error;
        ++files;
    }
}
