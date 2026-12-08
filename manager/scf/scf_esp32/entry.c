#include "q9scf_x86.h"
#include "module_calls.h"
uint32_t q9scfx_kcall(void *block) { return q9e_kcall(block); }
uint32_t q9scfx_drv_initcall(void *entry,void *globals)
{ return ((uint32_t(*)(void *))q9e_code((uintptr_t)entry))(globals); }
#define ENTRY(n) static uint32_t entry_##n(Q9SCFX_State *s,uint8_t *b,void *a) { return q9scfx_dispatch(s,n,b,a); }
ENTRY(0) ENTRY(1) ENTRY(2) ENTRY(3) ENTRY(4) ENTRY(5) ENTRY(6) ENTRY(7)
ENTRY(8) ENTRY(9) ENTRY(10) ENTRY(11) ENTRY(12) ENTRY(13) ENTRY(14) ENTRY(15)
uint32_t mod_entry(Q9SCFX_State *state)
{
    static void *const entries[]={entry_0,entry_1,entry_2,entry_3,entry_4,entry_5,entry_6,entry_7,
                          entry_8,entry_9,entry_10,entry_11,entry_12,entry_13,entry_14,entry_15};
    state->dispatch.count=16;
    for(unsigned i=0;i<16;i++) state->dispatch.entry[i]=entries[i];
    return 0;
}
