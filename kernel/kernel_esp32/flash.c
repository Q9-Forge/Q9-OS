/* System-only 512-byte RBF writes, confined to the /dd flash partition. */
#include "q9x86_sysglob.h"
#include "q9x86_errno.h"
#include "q9x86_cpu.h"
#include "q9x86_osproc.h"
extern int Q9E_FlashRom(uint32_t,const uint32_t *);
static uint32_t erase_block[1024];
static uint32_t write_sector(uint8_t *block,void *context)
{
    (void)context;
    uint32_t lba=Q9X_PbGet32(block,12);
    const uint8_t *data=(const void *)(uintptr_t)Q9X_PbGet32(block,16);
    if(lba>=8064 || !data)return Q9_ERR_PARAM;
    uint32_t address=0x10000U+(lba/8)*4096;
    const uint8_t *mapped=(const void *)(uintptr_t)(address+0x3f3f0000U);
    uint8_t *copy=(void *)erase_block;
    uint32_t flags=Q9X_IrqSave();
    unsigned offset=(lba%8)*512; int changed=0;
    for(unsigned i=0;i<4096;i++)copy[i]=mapped[i];
    for(unsigned i=0;i<512;i++) {if(copy[offset+i]!=data[i])changed=1;copy[offset+i]=data[i];}
    int error=changed?Q9E_FlashRom(address,erase_block):0;
    if(!error)for(unsigned i=0;i<4096;i++)if(mapped[i]!=copy[i]){error=1;break;}
    Q9X_IrqRestore(flags);
    return error?0xf5U:0; /* QErr$Write */
}
void Q9E_FlashInstall(void)
{
    (void)Q9X_SvcSet(&Q9X_g.svc,Q9X_SVC_SYSTEM,0xf2U,
        (uintptr_t)write_sector,0,0x51395356U,1,1);
}
