#include "module_calls.h"
#include "q9fman_32.h"
extern uint32_t sock_dispatch(void *,unsigned,uint8_t *,void *);
uint32_t sock_kcall(void *block) { return q9e_kcall(block); }
#define ENTRY(n) static uint32_t entry_##n(void *s,uint8_t *b,void *a) { return sock_dispatch(s,n,b,a); }
ENTRY(0) ENTRY(1) ENTRY(2) ENTRY(3) ENTRY(4) ENTRY(5) ENTRY(6) ENTRY(7)
ENTRY(8) ENTRY(9) ENTRY(10) ENTRY(11) ENTRY(12) ENTRY(13) ENTRY(14) ENTRY(15)
uint32_t mod_entry(Q9_FmDispatch *d)
{
    static void *const entries[]={entry_0,entry_1,entry_2,entry_3,entry_4,entry_5,entry_6,entry_7,
        entry_8,entry_9,entry_10,entry_11,entry_12,entry_13,entry_14,entry_15};
    d->count=sizeof entries/sizeof entries[0];
    for(unsigned i=0;i<d->count;i++) d->entry[i]=entries[i];
    return 0;
}
