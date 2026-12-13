/* Allocate and release identity-mapped controller storage through Q9. */
#include "q9x86_svcnum.h"
extern unsigned block_kcall(void *);

static void *dma_memory(void *old)
{
    uint32_t b[Q9X_PB_MAXSIZE/4] = {0};
    b[0] = (old ? Q9_SVC_SRTMEM : Q9_SVC_SRQMEM) | (Q9X_SVC_EDITION << 16);
    b[Q9X_PB_PARAMSIZE/4] = sizeof(b);
    b[Q9X_MEM_PTR/4] = (uintptr_t)old;
    b[Q9X_MEM_SIZE/4] = AHCI_BYTES + 1023;
    return block_kcall(b) ? 0 : (void *)b[Q9X_MEM_PTR/4];
}
