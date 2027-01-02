/* Exercise the real parameter-block IOMan through Q$Attach and Q$Detach. */
#include "q9rt.h"
#include "q9iosvc_32.h"

static void init_block(uint8_t *block,uint16_t code,uint32_t size)
{
    q9_putle16(block,Q9_PB_CODE,code);
    q9_putle16(block,Q9_PB_EDITION,1);
    q9_putle32(block,Q9_PB_PARAM_SIZE,size);
}

static uint32_t attach(const char *name,uint16_t mode,uint32_t *device)
{
    uint8_t block[Q9_IO_ATTACH_SIZE]={0};
    init_block(block,Q9_IO_ATTACH,sizeof(block));
    q9_putle32(block,Q9_IO_ATTACH_NAME,(uintptr_t)name);
    q9_putle16(block,Q9_IO_ATTACH_MODE,mode);
    uint32_t status=q9rt_syscall(block);
    *device=q9_getle32(block,Q9_IO_ATTACH_DEV);
    return status;
}

static uint32_t detach(uint32_t device)
{
    uint8_t block[Q9_IO_DETACH_SIZE]={0};
    init_block(block,Q9_IO_DETACH,sizeof(block));
    q9_putle32(block,Q9_IO_DETACH_DEV,device);
    return q9rt_syscall(block);
}

int32_t q9_main(void *state,const Q9X_ForkParam *parameters)
{
    (void)state;
    (void)parameters;
    const char *names[]={"null","pipe","d0"};
    for(unsigned cycle=0;cycle<3;++cycle) {
        uint32_t device;
        if(attach("badx",Q9_READ,&device)!=Q9_ERR_MNF || device) return 1;
        if(attach("badx",Q9_IO_ATTACH_LOOKUP,&device)!=Q9_ERR_MNF || device) return 2;
        for(unsigned i=0;i<sizeof(names)/sizeof(names[0]);++i) {
            if(attach(names[i],Q9_UPDATE,&device) || !device) return 3+i;
            uint32_t held;
            if(attach(names[i],Q9_IO_ATTACH_LOOKUP,&held) || held!=device) return 6+i;
            if(detach(device)) return 9+i;
            if(attach(names[i],Q9_IO_ATTACH_LOOKUP,&held)!=Q9_ERR_MNF || held) return 12+i;
        }
    }
    q9_putln(1,"PASS parameter-block device attachment rollback and console, pipe, disk reattach");
    return 0;
}
