/* Native module loading through IOMan. Included by runtime.c after io_service. */
/* Largest module file, and largest module image a process may run: 2 MiB. */
#define MAX_MODULE_FILE 0x200000U
#include "module_candidates.h"
#include "module_native.h"
static uint32_t module_alloc(size_t *,void **);
#include "module_file.h"
#ifdef Q9_NATIVE_IO_CODE_BYTES
static uint8_t io_code[Q9_NATIVE_IO_CODE_BYTES] __attribute__((aligned(4096)));
static Q9X_Arena io_code_arena;
#endif
static void release_module_group(uint8_t *group, uint32_t size)
{
#ifdef Q9_NATIVE_IO_CODE_BYTES
    if ((uintptr_t)group-(uintptr_t)io_code < sizeof(io_code)) {
        (void)Q9X_ArenaFree(&io_code_arena,group,size);
        return;
    }
#endif
    (void)Q9X_ArenaFree(arena,group,size);
}
static int sticky_module(const Q9X_ModDirEntry *entry)
{ return (entry->info.attributes&0x40) && !(init_config.compat&1); }
static int32_t module_links(const Q9X_ModDirEntry *entry)
{ return (int32_t)entry->link_count-module_state[entry-modules].debit; }
static void retire_boot_program(Q9X_ModDirEntry *entry)
{
    unsigned int slot=(unsigned int)(entry-modules);
    memset(&module_state[slot],0,sizeof(module_state[slot]));
    memset(entry,0,sizeof(*entry)); directory.count--;
}
static int group_idle(uint8_t *group, int pressure)
{
    for (unsigned int i=0;i<directory.capacity;i++) if (modules[i].module && modules[i].group==group) {
        if (modules[i].link_count || module_state[i].pinned || module_state[i].resident) return 0;
        if (!pressure && sticky_module(&modules[i]) && !module_state[i].debit) return 0;
    }
    return 1;
}
static void drop_group(uint8_t *group, uint32_t size)
{
    for (unsigned int i=0;i<directory.capacity;i++)
        if (modules[i].module && modules[i].group==group) retire_boot_program(&modules[i]);
    release_module_group(group,size);
}
static int reclaim_modules(void)
{
    int reclaimed=0;
    for (unsigned int i=0;i<directory.capacity;i++) if (modules[i].module && modules[i].group &&
        group_idle(modules[i].group,1)) {
        drop_group(modules[i].group,modules[i].group_size); reclaimed=1;
    }
    return reclaimed;
}
static uint32_t module_alloc(size_t *size, void **address)
{
    uint32_t error=Q9X_ArenaAlloc(arena,size,address);
    if (error==Q9_ERR_MEMFUL && reclaim_modules()) error=Q9X_ArenaAlloc(arena,size,address);
    return error;
}
#include "module_table.h"

/* A concatenated load is reclaimed only when every member is unused and released. */
static uint32_t unlink_module(Q9X_ModDirEntry *entry)
{
    if (!entry || !entry->module || !entry->link_count) return Q9_ERR_MNF;
    if (!entry->group) return Q9X_ModDirUnlink(&directory,entry);
    entry->link_count--;
    if (group_idle(entry->group,0)) drop_group(entry->group,entry->group_size);
    return 0;
}
static uint32_t unload_idle_sticky(Q9X_ModDirEntry *entry)
{
    if (!sticky_module(entry) || entry->link_count || module_state[entry-modules].debit) return Q9_ERR_MODBSY;
    module_state[entry-modules].debit=1;
    if (entry->group) {
        if (group_idle(entry->group,0)) drop_group(entry->group,entry->group_size);
    } else if (entry->info.type==Q9X_MT_PROGRAM) retire_boot_program(entry);
    return 0;
}
static int io_module_type(unsigned type)
{
    return type==Q9X_MT_DRIVER || type==Q9X_MT_FILEMAN || type==Q9X_MT_DESCRIPTOR;
}
static uint32_t module_link_error(const Q9X_ModDirEntry *entry)
{
    if (io_module_type(entry->info.type) && current && !superuser(current->owner)) return Q9_ERR_PERMIT;
    if (!(entry->info.attributes&0x80) && entry->link_count &&
        !(current && current->chain_loading && entry==current->module && entry->link_count==1)) return Q9_ERR_MODBSY;
    if (!module_readable(entry,current?current->owner:0)) return Q9_ERR_PERMIT;
    return entry->link_count==UINT16_MAX?Q9_ERR_MODBSY:0;
}
static uint32_t link_module(Q9X_ModDirEntry *entry)
{
    uint32_t error=module_link_error(entry);
    return error?error:Q9X_ModDirLinkEntry(&directory,entry);
}
static Q9X_ModDirEntry *module_at_index(uint64_t index)
{
    for (unsigned int i=0;i<directory.capacity;i++) if (modules[i].module) {
        if (!index) return &modules[i];
        index--;
    }
    return 0;
}
static int same_module_name(const char *a, const char *b)
{
    while (*a || *b) {
        unsigned int x=(unsigned char)*a++,y=(unsigned char)*b++;
        if(x>='A' && x<='Z') x+='a'-'A';
        if(y>='A' && y<='Z') y+='a'-'A';
        if(x!=y) return 0;
    }
    return 1;
}
static uint32_t load_module_file(const char *name, uint32_t mode, Q9X_ModDirEntry **first)
{
    *first=0;
    int mark_sticky=(mode&Q9A_LOAD_STICKY)!=0;
    mode&=~Q9A_LOAD_STICKY;
    if (mode!=0 && mode!=1 && mode!=4 && mode!=5) return Q9_ERR_PARAM;
    void *temporary=0,*allocation=0;size_t temporary_size=0,allocation_size=0;
    uint32_t file_size=0;
    uint32_t error=read_module_file(name,mode,&temporary,&temporary_size,&file_size);
    if(error) return error;
    int64_t size=file_size;
    struct module_candidate single;
    uint32_t candidate_capacity=module_candidate_count(temporary,file_size);
    size_t candidate_bytes=(size_t)candidate_capacity*sizeof(struct module_candidate);
    struct module_candidate *candidates=&single;
    if(candidate_capacity>1) error=module_alloc(&candidate_bytes,(void **)&candidates);
    uint32_t count=0, total=0, new_count=0;
    for (uint32_t offset=0;!error && offset<(uint32_t)size;) {
        if (count==candidate_capacity) { error=Q9_ERR_BMID; break; }
        struct module_candidate *candidate=&candidates[count];
        const uint8_t *m=(const uint8_t *)temporary+offset;
        enum Q9X_ModuleError valid=Q9X_ValidateModule(m,(uint32_t)size-offset,&candidate->info);
        if (valid!=Q9X_MODULE_OK) { error=valid==Q9X_MODULE_BAD_PARITY?Q9_ERR_BMHP:Q9_ERR_BMID; break; }
        Q9X_ModuleInfo *info=&candidate->info;
        if (!q9a_module_integrity(m,info->size)) { error=Q9_ERR_BMCRC; break; }
        if (q9a_read32(m+0x18) || q9a_read32(m+0x1c) || q9a_read32(m+0x20) || info->data_size>Q9A_MAX_MODULE_DATA) {
            error=Q9_ERR_NEMOD; break;
        }
        /* The first member owns the group's explicit link and release rights. */
        if (count && io_module_type(info->type)!=io_module_type(candidates[0].info.type)) {
            error=Q9_ERR_NEMOD; break;
        }
        if (io_module_type(info->type)) {
            /* Fork/Chain use execute mode. Only explicit data-directory loads
               may publish privileged I/O code, including inside a bundle. */
            if (mode!=1 || mark_sticky) { error=Q9_ERR_NEMOD; break; }
            if (!superuser(current->owner)) { error=Q9_ERR_PERMIT; break; }
            uint32_t e=info->exec_offset;
            if (info->language!=1 || e<88 || (e&3) || e>=info->name_offset ||
                (info->type==Q9X_MT_DESCRIPTOR ?
                    (info->data_size || info->stack_size || info->data_bias ||
                     Q9X_ModuleRequiresRelocation(info) || (info->attributes&Q9X_MA_SUPSTAT)) :
                    !q9a_driver_profile(m,info))) {
                error=Q9_ERR_NEMOD; break;
            }
        } else if (info->type!=Q9X_MT_PROGRAM && info->type!=Q9X_MT_DATA) {
            error=Q9_ERR_NEMOD; break;
        }
        if (info->type==Q9X_MT_PROGRAM && (info->language!=1 || (info->attributes&Q9X_MA_SUPSTAT) ||
            !q9a_data_valid(m,info) || !q9a_program_profile(m,info->exec_offset,info->idata_offset) || info->stack_size<4096 || info->stack_size>65536)) {
            error=Q9_ERR_NEMOD; break;
        }
        if (info->type==Q9X_MT_DATA && (info->stack_size || info->idata_offset || info->idref_offset || info->data_bias)) {
            error=Q9_ERR_BMID; break;
        }
        candidate->source=offset; candidate->destination=0; candidate->entry=0;
        /* Reuse a resident module of this name/type, including a newer revision. */
        (void)Q9X_ModDirFind(&directory,(const char *)m+info->name_offset,info->type,&candidate->entry);
        for (uint32_t j=0;j<count;j++) {
            const uint8_t *previous=(const uint8_t *)temporary+candidates[j].source;
            if (info->type==candidates[j].info.type && same_module_name((const char *)m+info->name_offset,
                (const char *)previous+candidates[j].info.name_offset)) { error=Q9_ERR_KWNMOD; break; }
        }
        if(error) break;
        if (!candidate->entry) {
            uint32_t alignment=(info->type==Q9X_MT_DATA || info->type==Q9X_MT_DESCRIPTOR)?16:4096;
            total=(total+alignment-1)&~(alignment-1);
            candidate->destination=total;
            total+=(info->size+15U)&~15U; new_count++;
        }
        offset+=info->size; count++;
    }
    /* A resident first module cannot own a second allocation as its load group. */
    if (!error && new_count && candidates[0].entry) error=Q9_ERR_MODBSY;
    /* Check linkability before changing the directory. */
    if (!error) {
        Q9X_ModDirEntry candidate={.module=(const uint8_t *)temporary,.info=candidates[0].info};
        error=module_link_error(candidates[0].entry?candidates[0].entry:&candidate);
    }
    for (uint32_t i=0;i<count;i++) if(candidates[i].entry) module_state[candidates[i].entry-modules].pinned=1;
    /* Transfer the input allocation only when every published image stays at
       its existing offset; otherwise retain the aligned-copy fallback. */
    int reuse=!error && !((uintptr_t)temporary&4095) && new_count==count && total && total<=temporary_size;
    for(uint32_t i=0;reuse && i<count;i++)
        if(candidates[i].source!=candidates[i].destination) reuse=0;
#ifdef Q9_NATIVE_IO_CODE_BYTES
    /* Never execute I/O code in the user-writable file buffer. Page-sized
       allocations also keep all group members aligned without padding the base. */
    if (!error && total && io_module_type(candidates[0].info.type)) {
        reuse=0;
        if (!io_code_arena.total_size)
            error=Q9X_ArenaAddRegion(&io_code_arena,io_code,sizeof(io_code));
        allocation_size=(total+4095U)&~4095U;
        if (!error) error=Q9X_ArenaAlloc(&io_code_arena,&allocation_size,&allocation);
    }
#endif
    if(reuse) { allocation=temporary;allocation_size=temporary_size; }
    if (!error && total && !reuse && !allocation) {
        allocation_size=(size_t)total+4095;
        error=module_alloc(&allocation_size,&allocation);
    }
    if (!error && new_count>directory.capacity-directory.count) {
        (void)reclaim_modules();
        uintptr_t old_base=(uintptr_t)modules;
        error=reserve_module_slots(new_count);
        if(!error && old_base!=(uintptr_t)modules)
            for(uint32_t i=0;i<count;i++) if(candidates[i].entry)
                candidates[i].entry=modules+((uintptr_t)candidates[i].entry-old_base)/sizeof(*modules);
    }
    if (!error) {
        uint8_t *base=(uint8_t *)(((uintptr_t)allocation+4095)&~(uintptr_t)4095);
        for (uint32_t i=0;i<count;i++) if (!candidates[i].entry) {
            const struct module_candidate *candidate=&candidates[i];
            uint8_t *image=base+candidate->destination;
            if(!reuse) memcpy(image,(const uint8_t *)temporary+candidate->source,candidate->info.size);
            publish_code(image,candidate->info.size);
            error=Q9X_ModDirInsert(&directory,image,candidate->info.size,&candidates[i].entry);
            if(error) break;
            candidates[i].entry->group=allocation; candidates[i].entry->group_size=(uint32_t)allocation_size;
        }
        if (!error) { *first=candidates[0].entry; error=link_module(*first); }
    }
    if(!error && mark_sticky) for(uint32_t i=0;i<count;i++)
        candidates[i].entry->info.attributes|=0x40;
    for(unsigned int i=0;i<directory.capacity;i++) module_state[i].pinned=0;
    if (error && allocation) {
        for (unsigned int i=0;i<directory.capacity;i++) if(modules[i].module && modules[i].group==allocation) {
            retire_boot_program(&modules[i]);
        }
        release_module_group(allocation,(uint32_t)allocation_size); *first=0;
    }
    if (error) *first=0;
    if(candidates && candidates!=&single) system_release(candidates,candidate_bytes);
    if (temporary && !reuse) (void)Q9X_ArenaFree(arena,temporary,temporary_size);
    return error;
}
