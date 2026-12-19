/* BCM2835 RNG, polled SCF input. The descriptor supplies the physical
 * register base. Refuse stalled hardware or repeated full words.
 * Register reference: drivers/char/hw_random/bcm2835-rng.c in Linux. */
#include "q9scfdrv.h"
#include "q9errno.h"
struct rng {
    Q9_ScfDrvStatus ops;
    uint32_t word,last;
    unsigned left,seen,failed;
};
static volatile uint32_t *regs(Q9_DevList *dev)
{
    return (volatile uint32_t *)(uintptr_t)dev->port;
}
static uint32_t start(void *state,Q9_DevList *dev)
{
    struct rng *r=state;
    r->left=r->seen=r->failed=0;
    volatile uint32_t *p=regs(dev);
    if(!p || (uintptr_t)p!=Q9_RNG_BASE) return Q9_ERR_NOTRDY;
    if(!(p[0]&1)) { p[1]=0x40000;p[0]=1; }
    return 0;
}
static uint32_t stop(void *state,Q9_DevList *dev)
{
    (void)dev;
    struct rng *r=state;
    r->last=r->word=r->left=0;
    return 0;
}
static int32_t ready(void *state,Q9_DevList *dev)
{
    struct rng *r=state;
    if(r->failed) return Q9_SCFDRV_EOF;
    return (int32_t)(r->left+4*(regs(dev)[1]>>24));
}
static int32_t read_byte(void *state,Q9_DevList *dev)
{
    struct rng *r=state;
    if(r->failed) return Q9_SCFDRV_EOF;
    if(!r->left) {
        volatile uint32_t *p=regs(dev);
        unsigned polls=1000000;
        while(!(p[1]>>24) && --polls) {}
        if(!polls) { r->failed=1;return Q9_SCFDRV_EOF; }
        uint32_t value=p[2];
        if(r->seen && value==r->last) { r->failed=1;return Q9_SCFDRV_EOF; }
        r->seen=1;r->last=r->word=value;r->left=4;
    }
    int byte=r->word&255;
    r->word>>=8;r->left--;
    return byte;
}
static uint32_t status(void *state,Q9_DevList *dev,uint16_t code,void *param)
{
    (void)state;(void)dev;(void)code;(void)param;
    return Q9_ERR_UNKSVC;
}
uint32_t rng_driver(struct rng *r)
{
    r->ops.base=(Q9_ScfDrvDispatch){Q9_SCFDRV_EXCLUSIVE_MAGIC,start,stop,read_byte,NULL,ready};
    r->ops.getstat=status;
    return 0;
}
