/* QEMU fixture: exercise I$Open and I$Write directly on named sound paths. */
#include "q9rt.h"
#include "q9errno.h"

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    (void)state;
    if (fp->param_size && fp->params[0] == 'm') {
        int path = q9_open("/snd/out/headphones", Q9_WRITE);
        if (path >= 0) q9_close(path);
        if (path != -Q9_ERR_NOTRDY) return Q9_ERR_PARAM;
        q9_putln(1, "Missing headphones returned 246");
        return 0;
    }

    int path = q9_open("/snd/out/line_out", Q9_WRITE);
    if (path < 0) return -path;
    int16_t pcm[960];
    for (unsigned i = 0; i < sizeof pcm / sizeof pcm[0]; ++i)
        pcm[i] = 3000;
    for (unsigned period = 0; period < 180;) {
        int n = q9_write(path, pcm, sizeof pcm);
        if (n == (int)sizeof pcm) {
            ++period;
        } else if (n != -Q9_ERR_NOTRDY || q9_sleep(2) < 0) {
            q9_close(path);
            return n < 0 ? -n : Q9_ERR_NOTRDY;
        }
    }
    int error = q9_close(path);
    if (error < 0) return -error;
    q9_putln(1, "Named line-out playback complete");
    return 0;
}
