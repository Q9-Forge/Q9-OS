#include "drivers/profile.h"
#include "module_format.h"
extern const unsigned char fixture[],fixture_end[];
static unsigned char state_a[4096] __attribute__((aligned(4096)));
static unsigned char state_b[4096] __attribute__((aligned(4096)));
static unsigned char copy[16384] __attribute__((aligned(4096)));
static uint32_t hash(const unsigned char *p,unsigned n) { uint32_t h=0;while(n--)h=h*31+*p++;return h; }
int test(void)
{
    Q9X_ModuleInfo info;
    unsigned size=(unsigned)(fixture_end-fixture);
    if(size>sizeof(copy)) return 12;
    if(Q9X_ValidateModule(fixture,size,&info)!=Q9X_MODULE_OK) return 13;
    if(!q9a_module_integrity(fixture,size)) return 14;
    if(!q9a_driver_profile(fixture,&info)) return 15;
    uint32_t before=hash(fixture,size);
    for(unsigned i=0;i<size;i++) copy[i]=fixture[i];
    if(!q9a_data_initialize(fixture,&info,state_a,sizeof(state_a),(uintptr_t)fixture,(uintptr_t)state_a) ||
       !q9a_data_initialize(copy,&info,state_b,sizeof(state_b),(uintptr_t)copy,(uintptr_t)state_b)) return 2;
    struct q9a_driver_instance a={state_a,(q9a_driver_entry)(uintptr_t)(fixture+info.exec_offset)};
    struct q9a_driver_instance b={state_b,(q9a_driver_entry)(uintptr_t)(copy+info.exec_offset)};
    __asm__ volatile("mov x28,#0x1234; dsb sy; ic iallu; dsb sy; isb":::"memory");
    if(q9a_driver_call(&a,Q9D_READ,0,0)!=8 || q9a_driver_call(&b,Q9D_READ,0,0)!=8) return 3;
    if(q9a_driver_call(&a,Q9D_START,20,0) || q9a_driver_call(&b,Q9D_START,30,0)) return 4;
    if(q9a_driver_call(&a,Q9D_POLL,(uintptr_t)&b,5)!=55) return 5;
    if(q9a_driver_call(&a,Q9D_READ,0,0)!=21 || q9a_driver_call(&b,Q9D_READ,0,0)!=36) return 6;
    uint64_t saved;__asm__ volatile("mov %0,x28":"=r"(saved));
    if(saved!=0x1234 || hash(fixture,size)!=before || hash(copy,size)!=before) return 7;
    copy[info.exec_offset+8]^=1;
    if(q9a_driver_profile(copy,&info)) return 8;
    copy[info.exec_offset+8]^=1;
    Q9X_ModuleInfo bad=info;bad.stack_size=16;if(q9a_driver_profile(copy,&bad)) return 9;
    bad=info;bad.attributes=0;if(q9a_driver_profile(copy,&bad)) return 10;
    bad=info;bad.data_size=0;if(q9a_driver_profile(copy,&bad)) return 11;
    return 0;
}
