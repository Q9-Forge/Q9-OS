#include "q9raw.h"
#include "q9errno.h"
#include "rdrand.h"

int64_t q9a_driver_dispatch(void *state,uint64_t op,uintptr_t unit,uintptr_t b)
{
    (void)state;
    if(op==Q9D_START) return pc_rng_available()?0:-Q9_ERR_NOTRDY;
    if(op==Q9D_STOP || op==Q9_RAW_CLOSE) return 0;
    if(unit) return -Q9_ERR_BPNAM;
    if(op==Q9_RAW_OPEN) return b==1?0:-Q9_ERR_BMODE;
    if(op!=Q9D_READ || !b) return -Q9_ERR_UNKSVC;
    struct q9_raw_span *s=(void *)b;
    unsigned word=0;
    for(unsigned i=0;i<s->count;i++) {
        if(!(i%4) && !pc_rng_word(&word)) return -Q9_ERR_NOTRDY;
        s->bytes[i]=(uint8_t)word;
        word>>=8;
    }
    return s->count;
}
