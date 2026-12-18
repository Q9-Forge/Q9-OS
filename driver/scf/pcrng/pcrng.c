/* SCF exclusive input. No fallback if RDRAND is absent or fails. */
#include "rdrand.h"
#include "q9scfdrv.h"
#include "q9errno.h"

struct rng {
    Q9_ScfDrvStatus ops;
    unsigned word,left,failed;
};
_Static_assert(sizeof(struct rng)<=64,"RNG statics");

static uint32_t stop(void *state,Q9_DevList *dev)
{
    (void)dev;
    struct rng *r=state;
    r->word=r->left=r->failed=0;
    return 0;
}

static uint32_t start(void *state,Q9_DevList *dev)
{
    stop(state,dev);
    return pc_rng_available() ? 0 : Q9_ERR_NOTRDY;
}

static int32_t ready(void *state,Q9_DevList *dev)
{
    (void)dev;
    struct rng *r=state;
    if(r->failed) return Q9_SCFDRV_EOF;
    if(r->left) return (int32_t)r->left;
    if(pc_rng_word(&r->word)) {
        r->left=4;
        return 4;
    }
    r->failed=1;
    return Q9_SCFDRV_EOF;
}

static int32_t read_byte(void *state,Q9_DevList *dev)
{
    struct rng *r=state;
    if(ready(state,dev)<=0) return Q9_SCFDRV_EOF;
    int byte=r->word&255;
    r->word>>=8;
    r->left--;
    return byte;
}

static uint32_t status(void *state,Q9_DevList *dev,uint16_t code,void *data)
{
    (void)state;(void)dev;(void)code;(void)data;
    return Q9_ERR_UNKSVC;
}

uint32_t rng_driver(struct rng *r)
{
    r->ops.base=(Q9_ScfDrvDispatch){Q9_SCFDRV_EXCLUSIVE_MAGIC,start,stop,read_byte,NULL,ready};
    r->ops.getstat=status;
    return 0;
}
