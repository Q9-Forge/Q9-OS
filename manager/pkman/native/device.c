#include "q9raw.h"
#include "q9errno.h"
#include "../common/pty.h"
static struct q9_pty pairs[2];
int64_t q9a_driver_dispatch(void *state,uint64_t op,uintptr_t unit,uintptr_t b)
{
    (void)state;
    if(op==Q9D_START || op==Q9D_STOP) return 0;
    if(unit>=2) return -Q9_ERR_PARAM;
    struct q9_pty *p=&pairs[unit];
    switch(op) {
    case Q9_RAW_OPEN:
        if(b!=3 || p->master || p->slave) return -Q9_ERR_EVBUSY;
        *p=(struct q9_pty){.master=1};return 0;
    case Q9_RAW_CLOSE:p->master=0;return 0;
    case Q9_TTY_OPEN:
        if(!p->master || p->slave) return -Q9_ERR_NOTRDY;
        p->slave=1;return 0;
    case Q9_TTY_CLOSE:p->slave=0;p->hung_up=1;return 0;
    case Q9_TTY_READY:return p->input.used?(int)p->input.used:p->master?-Q9_ERR_NOTRDY:-Q9_ERR_EOF;
    case Q9_TTY_INPUT:return p->master?pty_take(&p->input):-Q9_ERR_EOF;
    case Q9_TTY_OUTPUT:return p->master && pty_put(&p->output,b)?0:-Q9_ERR_EAGAIN;
    /* Nobody reads after a hangup. Let the program run to its end. */
    case Q9_TTY_ACCEPTS:return !p->master || b<=Q9_PTY_CAP-p->output.used;
    case Q9D_READ:case Q9D_WRITE: {
        struct q9_raw_span *s=(void *)b;
        unsigned i=0;
        if(!s || !p->master) return -Q9_ERR_BPNUM;
        while(i<s->count) {
            if(op==Q9D_READ) {
                int c=pty_take(&p->output);
                if(c<0) break;
                s->bytes[i]=c;
            } else if(!p->slave || !pty_put(&p->input,s->bytes[i])) break;
            i++;
        }
        return i?(int)i:p->hung_up?-Q9_ERR_EOF:-Q9_ERR_EAGAIN;
    }
    default:return -Q9_ERR_UNKSVC;
    }
}
