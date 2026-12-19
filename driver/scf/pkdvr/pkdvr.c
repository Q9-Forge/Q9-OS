/* SCF end of the pseudo-terminal. IOMan shares unit_static with PKMAN. */
#include "q9scfdrv.h"
#include "q9errno.h"
#include "q9io_abi.h"
#include "q9endian.h"
#include "../../../manager/pkman/common/pty.h"
#ifdef Q9_PKDVR_CALL
extern unsigned pk_call(void *);
#include "wait.h"
#else
extern unsigned pk_wait(void);
#endif

static uint32_t attach(void *state,Q9_DevList *dev)
{
    (void)state;
    struct q9_pty *p=dev->unit_static;
    if(!p || dev->unit_static_size<sizeof *p) return Q9_ERR_PARAM;
    if(!p->master || p->master!=dev->cur_process || p->hung_up) return Q9_ERR_PERMIT;
    p->slave=1;
    return 0;
}
static uint32_t detach(void *state,Q9_DevList *dev)
{
    (void)state;
    struct q9_pty *p=dev->unit_static;
    p->slave=0;p->hung_up=1;
    return 0;
}
static int32_t ready(void *state,Q9_DevList *dev)
{
    (void)state;
    struct q9_pty *p=dev->unit_static;
    return p->master?(int)p->input.used:Q9_SCFDRV_EOF;
}
static int32_t receive(void *state,Q9_DevList *dev)
{
    struct q9_pty *p=dev->unit_static;
    int n=ready(state,dev);
    return n>0?pty_take(&p->input):n?n:Q9_SCFDRV_AGAIN;
}
static uint32_t send_byte(void *state,Q9_DevList *dev,uint8_t c)
{
    (void)state;
    struct q9_pty *p=dev->unit_static;
    while(p->master) {
        if(pty_put(&p->output,c)) return 0;
        if(pk_wait()) return Q9_ERR_USIGP;
    }
    return Q9_ERR_EOF;
}
static uint32_t status(void *state,Q9_DevList *dev,uint16_t code,void *buffer)
{
    (void)state;(void)dev;
    if(code!=Q9A_SS_WSIZE) return Q9_ERR_UNKSVC;
    if(!buffer) return Q9_ERR_PARAM;
    q9_putle32(buffer,0,Q9_PTY_GRID);
    return 0;
}
uint32_t pk_driver(Q9_ScfDrvStatus *table)
{
    table->getstat=status;
    Q9_ScfDrvDispatch *ops=&table->base;
    ops->magic=Q9_SCFDRV_EXCLUSIVE_MAGIC;
    ops->init=attach;ops->term=detach;
    ops->read_byte=receive;ops->write_byte=send_byte;ops->ready_count=ready;
    return 0;
}
