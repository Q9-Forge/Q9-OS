/* Relocatable Xtensa commands. Keep the sealed module for inspection, copy
 * text to instruction RAM and constants to byte-addressable data RAM. */
#include "q9k_sysglob.h"
#include "q9errno.h"
#include "q9k_string.h"
#include "../kernel_common/boot_arena.h"
#include "../kernel_common/crc24.h"
#define QXR1 0x31525851U
static Q9X_Arena code_arena;
static struct loaded {
    uint8_t *module;
    void *code, *constants;
    size_t code_size, constants_size;
} loaded[Q9X_CFG_NMODULES];
uint32_t Q9E_CodeMemoryInit(const struct q9_boot_memory *memory)
{
    /* Instruction-only banks must not also enter the byte allocator. */
    for(unsigned long i=0;i<q9_boot_u32(memory->bytes+8);i++) {
        unsigned long caps=q9_boot_u32(memory->bytes+16+i*24+16);
        if((caps&(Q9_BOOT_RAM_BYTE|Q9_BOOT_RAM_EXEC))==(Q9_BOOT_RAM_BYTE|Q9_BOOT_RAM_EXEC))
            return Q9_ERR_PARAM;
    }
    Q9X_ArenaInit(&code_arena);
    return q9_boot_arena_import_caps(&code_arena,memory,16,Q9_BOOT_RAM_EXEC);
}
static uint32_t word(const uint8_t *p)
{ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
int Q9E_NativeReadable(uint32_t address,uint32_t size)
{
    for(unsigned i=0;i<Q9X_CFG_NMODULES;i++) if(loaded[i].module && loaded[i].constants) {
        uint32_t base=(uint32_t)(uintptr_t)loaded[i].constants;
        uint32_t length=word(loaded[i].module+80)-word(loaded[i].module+76);
        if(address>=base && size<=length && address-base<=length-size)return 1;
    }
    return 0;
}
void Q9E_ReleaseNative(uint8_t *module)
{
    for(unsigned i=0;i<Q9X_CFG_NMODULES;i++) if(loaded[i].module==module) {
        if(loaded[i].code)Q9X_ArenaFree(&code_arena,loaded[i].code,loaded[i].code_size);
        if(loaded[i].constants)Q9X_ArenaFree(&Q9X_g.arena,loaded[i].constants,loaded[i].constants_size);
        memset(&loaded[i],0,sizeof(loaded[i]));
        return;
    }
}
/* Owns memory on every return path. One native module per command file. Errors as on ARM64:
 * no sync word Q9_ERR_BMID (no module), header Q9_ERR_BMHP, CRC Q9_ERR_BMCRC, layout and
 * relocation table Q9_ERR_NEMOD (not executable). */
uint32_t Q9E_LoadNative(uint8_t *memory,uint32_t size,size_t granted,Q9X_ModDirEntry **first)
{
    Q9X_ModuleInfo info;
    uint32_t text,table,count,crc,error=Q9_ERR_BMHP;
    struct loaded *allocation=0;
    enum Q9X_ModuleError valid=Q9X_ValidateModule(memory,size,&info);
    *first=0;
    if(valid==Q9X_MODULE_BAD_SYNC){error=Q9_ERR_BMID;goto fail;}
    if(valid!=Q9X_MODULE_OK || info.size!=size)goto fail;
    error=Q9_ERR_NEMOD;
    if(word(memory+72)!=QXR1 || size<100)goto fail;
    text=word(memory+76);table=word(memory+80);
    if(text<96 || (text&3) || table<text || (table&3) || table>size-8 ||
       info.exec_offset<88 || info.exec_offset>=text)goto fail;
    count=word(memory+table);
    if(count>(size-table-8)/8 || table+4+count*8!=size-4)goto fail;
    crc=q9_crc24_update(memory,size-3,Q9_CRC24_START);
    if(((~crc)&Q9_CRC24_MASK)!=((uint32_t)memory[size-3]<<16 | (uint32_t)memory[size-2]<<8 | memory[size-1])) {
        error=Q9_ERR_BMCRC;goto fail;
    }
    /* Check every fixup before allocation or writes, including duplicates. */
    uint32_t previous=0;
    for(uint32_t i=0;i<count;i++) {
        uint32_t at=word(memory+table+4+i*8),target=word(memory+table+8+i*8);
        uint32_t relative=target&0x7fffffffU;
        if(at<88 || (at&3) || at>table-4 || (i && at<=previous) ||
           relative>=((target>>31)?text:table-text))goto fail;
        previous=at;
    }
    for(unsigned i=0;i<Q9X_CFG_NMODULES;i++) if(!loaded[i].module){allocation=&loaded[i];break;}
    if(!allocation){error=Q9_ERR_DIRFUL;goto fail;}
    allocation->module=memory;allocation->code_size=text;
    error=Q9X_ArenaAlloc(&code_arena,&allocation->code_size,&allocation->code);
    if(error)goto fail;
    if(table>text) {
        allocation->constants_size=table-text;
        error=Q9X_ArenaAlloc(&Q9X_g.arena,&allocation->constants_size,&allocation->constants);
        if(error)goto fail;
        memcpy(allocation->constants,memory+text,table-text);
    }
    /* ESP32 IRAM permits aligned 32-bit data accesses only. */
    volatile uint32_t *code=allocation->code;
    for(uint32_t i=0;i<text;i+=4)code[i/4]=word(memory+i);
    for(uint32_t i=0;i<count;i++) {
        uint32_t at=word(memory+table+4+i*8),target=word(memory+table+8+i*8);
        uint32_t value=(uint32_t)(uintptr_t)((target>>31)?allocation->code:allocation->constants)+(target&0x7fffffffU);
        if(at<text)code[at/4]=value;
        else {
            uint8_t *p=(uint8_t *)allocation->constants+at-text;
            p[0]=value;p[1]=value>>8;p[2]=value>>16;p[3]=value>>24;
        }
    }
    __asm__ volatile("memw; isync" ::: "memory");
    error=Q9X_ModDirInsert(&Q9X_g.moddir,memory,size,first);
    if(error==Q9_ERR_KWNMOD) {
        error=Q9X_ModDirFind(&Q9X_g.moddir,(const char *)memory+info.name_offset,info.type,first);
        if(!error)error=Q9X_ModDirLinkEntry(&Q9X_g.moddir,*first);
        goto fail;
    }
    if(error)goto fail;
    (*first)->info.exec_offset=(uint32_t)(uintptr_t)allocation->code+info.exec_offset-(uint32_t)(uintptr_t)memory;
    Q9X_ModDirSetGroup(&Q9X_g.moddir,memory,(uint32_t)granted);
    return Q9X_ModDirLinkEntry(&Q9X_g.moddir,*first);
fail:
    Q9E_ReleaseNative(memory);
    Q9X_ArenaFree(&Q9X_g.arena,memory,granted);
    return error;
}
