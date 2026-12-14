/* Bind the boot-resident platform module; no board register accesses here. */
#include <stdarg.h>
#include "platform.h"
#include "q9_port.h"
#include "q9k_console.h"
#include "q9k_fmt.h"
#include "q9k_sysglob.h"
#include "q9errno.h"
#include "q9k_string.h"
static struct q9e_platform_ops ops;
static const uint8_t *platform_module;
static Q9X_ModuleInfo platform_info;
static int callback(uintptr_t address)
{
    uintptr_t start=Q9E_CodeAddress((uintptr_t)platform_module);
    return address>=start && address-start<platform_info.size;
}
void Q9E_BootKernel(uint32_t signature,const struct q9e_boot_handoff *handoff)
{
    extern void Q9X_KernelMain(uint32_t,uint32_t);
    if(signature!=Q9X_LOADER_MAGIC || !handoff || handoff->common.range_count!=1)goto fail;
    uintptr_t base=handoff->common.ranges[0].base,size=handoff->common.ranges[0].size;
    uintptr_t address=handoff->platform;
    if(base!=Q9E_BOOT_BASE || size>Q9E_BANK_SIZE || address<base || address-base>=size)goto fail;
    platform_module=(const void *)address;
    if(Q9X_ValidateModule(platform_module,size-(address-base),&platform_info)!=Q9X_MODULE_OK ||
       platform_info.type!=Q9X_MT_SYSTEM || platform_info.language!=1 ||
       !platform_info.data_size || platform_info.data_size>8192 ||
       platform_info.size-platform_info.name_offset<9 ||
       memcmp(platform_module+platform_info.name_offset,"platform",9))goto fail;
    q9e_platform_init initialize=(q9e_platform_init)Q9E_CodeAddress(address+platform_info.exec_offset);
    if(initialize(&ops) || ops.abi!=Q9E_PLATFORM_ABI || ops.size!=sizeof(ops) ||
       !callback((uintptr_t)ops.put) || !callback((uintptr_t)ops.timer_init) ||
       !callback((uintptr_t)ops.timer_ack) || !callback((uintptr_t)ops.timer_enable) ||
       !callback((uintptr_t)ops.idle) || !callback((uintptr_t)ops.halt) ||
       !callback((uintptr_t)ops.reset) || !callback((uintptr_t)ops.write_sector))goto fail;
    Q9X_KernelMain(signature,(uintptr_t)&handoff->common);
fail:
    Q9X_IrqDisable();for(;;){}
}
uint32_t Q9E_BindPlatform(void)
{
    Q9X_ModDirEntry *entry=0;
    uint32_t error=Q9X_ModDirLink(&Q9X_g.moddir,"platform",Q9X_MT_SYSTEM,&entry);
    if(error)return error;
    if(entry->module!=platform_module)return Q9_ERR_BMID;
    size_t size=platform_info.data_size;
    error=Q9X_ArenaAlloc(&Q9X_g.arena,&size,&ops.context);
    if(error)return error;
    memset(ops.context,0,size);
    return 0;
}
static void put(void *unused,char c)
{ (void)unused;if(c=='\n')ops.put('\r');ops.put((unsigned char)c); }
void Q9X_ConsoleInit(void) {}
void Q9X_ConsoleWrite(const char *s,uint32_t n) {while(n--)put(0,*s++);}
void Q9X_KPrintf(const char *fmt,...)
{ uint32_t flags=Q9X_IrqSave();va_list ap;va_start(ap,fmt);Q9X_VFormat(put,0,fmt,ap);va_end(ap);Q9X_IrqRestore(flags); }
void Q9X_Shutdown(int failed)
{ Q9X_IrqDisable();Q9X_KPrintf("Q9 ESP32 stopped (%u)\n",failed);ops.halt();for(;;){} }
void Q9X_PicInit(void) {}
uint32_t Q9X_PlatformReset(void) { Q9X_IrqDisable();ops.reset();for(;;){} }
void Q9X_PitInit(uint32_t hz) {ops.timer_init(ops.context,hz);}
void Q9X_PicEoi(uint8_t irq) {(void)irq;ops.timer_ack(ops.context);}
void Q9X_PicUnmask(uint8_t irq)
{ if(irq)Q9X_Panic("unsupported IRQ",0);ops.timer_enable(ops.context); }
void Q9E_PlatformIdle(void) {ops.idle();}
uint32_t Q9E_PlatformWrite(uint32_t lba,const uint8_t *data)
{ return ops.write_sector(ops.context,lba,data); }
