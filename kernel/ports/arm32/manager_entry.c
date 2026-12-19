#include "system.h"
#include "q9fman_32.h"
#ifdef Q9_PKMAN
extern uint32_t pk_dispatch(void *,unsigned,uint8_t *,void *);
#define DISPATCH pk_dispatch
#elif defined(Q9_SOCKMAN)
extern uint32_t sock_dispatch(void *,unsigned,uint8_t *,void *);
uint32_t sock_kcall(void *pb) { return arm_services()->call(pb); }
int sock_request(struct q9_net_job *r,void *p) { return arm_services()->socket_path(r,p); }
#define DISPATCH sock_dispatch
#elif defined(Q9_SCF)
#include "q9scf.h"
uint32_t q9scfx_kcall(void *block) { return arm_services()->call(block); }
#define INIT q9scfx_drv_initcall
#define DISPATCH q9scfx_dispatch
#else
extern uint32_t fat_dispatch(void *,unsigned,uint8_t *,void *);
#define INIT fat_initcall
#define DISPATCH fat_dispatch
#endif
#ifdef INIT
uint32_t INIT(void *pc,void *data) { return ((uint32_t(*)(void *))pc)(data); }
#endif

/* IOMan dispatches each operation by index, passing manager globals in r0. */
#define ENTRY(n) static uint32_t op##n(void *s,uint8_t *b,void *a) { return DISPATCH(s,n,b,a); }
ENTRY(0) ENTRY(1) ENTRY(2) ENTRY(3) ENTRY(4) ENTRY(5) ENTRY(6) ENTRY(7)
ENTRY(8) ENTRY(9) ENTRY(10) ENTRY(11) ENTRY(12) ENTRY(13) ENTRY(14) ENTRY(15)
uint32_t start_manager(Q9_FmDispatch *table)
{
    static void *const ops[]={op0,op1,op2,op3,op4,op5,op6,op7,op8,op9,op10,op11,op12,op13,op14,op15};
    table->count=Q9_FM_COUNT;
    for(unsigned i=0;i<Q9_FM_COUNT;i++) table->entry[i]=ops[i];
    return 0;
}
