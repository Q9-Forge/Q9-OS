/* Native block binding. Only export the GPT-validated Q9 volume on the selected port. */
#include "q9driver.h"
#include "ahci_host.h"

static struct ahci disk;
static unsigned char workspace[AHCI_BYTES+1023];

int64_t q9a_driver_dispatch(void *data,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)data;
    if(op==Q9D_START) {
        if(b>=32) return -246;
        if(disk.ready && disk.slice.count) return disk.unit==b ? 0 : -246;
        uintptr_t dma=((uintptr_t)workspace+1023)&~(uintptr_t)1023;
        if(bind_ahci_host(&disk,(unsigned)b,(void *)dma) || ahci_start(&disk)) return -246;
        if(ahci_select_q9(&disk)) {
            ahci_stop(&disk);
            return -249;
        }
        return 0;
    }
    if(op==Q9D_STOP) return ahci_stop(&disk)?-247:0;
    if(!disk.ready || !disk.slice.count) return -246;
    if(op==Q9D_PROBE) return 0;
    /* Never forward START or raw-disk operations after selecting the slice. */
    switch(op) {
    case Q9D_BLOCK_INFO:
    case Q9D_BLOCK_READ:
    case Q9D_BLOCK_WRITE:
    case Q9D_BLOCK_SYNC:
        return ahci_driver(&disk,op,a,b);
    default: return -208;
    }
}
