/* Concatenate binary files without line editing or terminator translation. */
#include "q9rt.h"
static int merge(const char *args, unsigned remaining)
{
    unsigned char data[2048];
    unsigned files = 0;
    for (;;) {
        while (remaining && (*args == ' ' || *args == '\t')) {
            ++args;
            --remaining;
        }
        if (!remaining || !*args || *args == '\r' || *args == '\n')
            return files ? 0 : 1;
        char name[256];
        unsigned len = 0;
        while (remaining && (unsigned char)*args > 32) {
            if (len == sizeof(name) - 1)
                return 1;
            name[len++] = *args++;
            --remaining;
        }
        if (!len)
            return 1;
        name[len] = 0;
        int fd = q9_open(name, Q9_READ);
        if (fd < 0)
            return -fd;
        int error = 0;
        while (!error) {
            int n = q9_read(fd, data, sizeof(data));
            if (!n || n == -211)
                break;
            if (n < 0) {
                error = -n;
                break;
            }
            for (int pos = 0; pos < n;) {
                int sent = q9_write(Q9_PATH_STDOUT, data + pos, n - pos);
                if (sent <= 0) {
                    error = sent ? -sent : 1;
                    break;
                }
                pos += sent;
            }
        }
        q9_close(fd);
        if (error)
            return error;
        ++files;
    }
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    (void)state;
    return fp && fp->params ? merge(fp->params, fp->param_size) : 1;
}

int q9a_program(const char *args)
{
    return merge(args, q9_strlen(args));
}
