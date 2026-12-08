/* Persistent RBF volume at flash 0x10000, mapped at 0x3f400000. */
#include "q9rbfdrv_x86.h"
#include "module_calls.h"
#define SECTORS 8064u
#define BASE 0x3f400000u
static uint32_t init(void *s,Q9_DevList *d)
{ (void)s;return (uintptr_t)d->port==BASE ? 0 : 0xe1; }
static uint32_t term(void *s,Q9_DevList *d) { (void)s;(void)d;return 0; }
static uint32_t read_sec(void *s,Q9_DevList *d,uint32_t lba,uint8_t *out)
{
    (void)s;(void)d;
    if(lba>=SECTORS || !out)return 0xe1;
    const uint8_t *from=(const uint8_t *)(BASE+lba*512);
    for(unsigned i=0;i<512;i++)out[i]=from[i];
    return 0;
}
static uint32_t write_sec(void *s,Q9_DevList *d,uint32_t lba,const uint8_t *in)
{
    (void)s;(void)d;
    if(lba>=SECTORS || !in)return 0xe1;
    uint32_t block[5]={0x100f2U,0,sizeof(block),lba,(uintptr_t)in};
    return q9e_kcall(block);
}
uint32_t mod_entry(Q9_RbfDrvDispatch *s)
{
    s->magic=Q9_RBFDRV_MAGIC;s->init=init;s->term=term;
    s->read_sec=read_sec;s->write_sec=write_sec;return 0;
}
