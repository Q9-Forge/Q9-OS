/* System-only 512-byte RBF writes, confined to the /dd flash partition. */
#include "q9x86_sysglob.h"
#include "q9x86_errno.h"
#include "q9x86_port.h"
#include "q9x86_osproc.h"
extern uint32_t Q9E_PlatformWrite(uint32_t,const uint8_t *);
static uint32_t write_sector(uint8_t *block,void *context)
{
    (void)context;
    return Q9E_PlatformWrite(Q9X_PbGet32(block,12),
        (const uint8_t *)(uintptr_t)Q9X_PbGet32(block,16));
}
void Q9E_FlashInstall(void)
{
    (void)Q9X_SvcSet(&Q9X_g.svc,Q9X_SVC_SYSTEM,0xf2U,
        (uintptr_t)write_sector,0,0x51395356U,1,1);
}
