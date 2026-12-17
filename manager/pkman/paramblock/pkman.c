/* Master paths expose only binary I/O. SCF owns all terminal policy. */
#include "q9io_32.h"
#include "q9fman_32.h"
#include "q9iosvc_32.h"
#include "q9errno.h"
#include "q9endian.h"
#include "../common/pty.h"

uint32_t pk_dispatch(void *state,unsigned op,uint8_t *b,void *arg)
{
    (void)state;
    if(op==Q9_FM_ATTACH) {
        Q9_DevList *d=arg;
        return d->unit_static && d->unit_static_size>=sizeof(struct q9_pty)?0:Q9_ERR_PARAM;
    }
    if(op==Q9_FM_DETACH || op==Q9_FM_DUP) return 0;
    Q9_PathCom *pd=arg;
    struct q9_pty *p=pd->dev->unit_static;
    if(op==Q9_FM_OPEN) {
        if(pd->mode!=3) return Q9_ERR_BMODE;
        if(p->master || p->slave) return Q9_ERR_DEVBSY;
        p->master=pd->cur_process;
        p->hung_up=p->input.first=p->input.used=p->output.first=p->output.used=0;
        pd->state|=Q9_PD_LAST_CLOSE;
        return 0;
    }
    if(op==Q9_FM_CLOSE) {
        if(!pd->open_count) {
            p->master=0;
            p->input.used=p->output.used=0;
        }
        return 0;
    }
    if(op!=Q9_FM_READ && op!=Q9_FM_WRITE) return Q9_ERR_UNKSVC;
    uint8_t *data=(void *)(uintptr_t)q9_getle32(b,Q9_IO_READ_BUFFER);
    unsigned count=q9_getle32(b,Q9_IO_READ_COUNT),n=0;
    if(op==Q9_FM_READ) {
        while(n<count && p->output.used) data[n++]=(uint8_t)pty_take(&p->output);
    } else if(p->slave) {
        while(n<count && pty_put(&p->input,data[n])) n++;
    }
    q9_putle32(b,Q9_IO_READ_COUNT,n);
    if(n || !count) return 0;
    return p->hung_up?Q9_ERR_EOF:Q9_ERR_EAGAIN;
}
