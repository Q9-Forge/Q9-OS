/* Native module loading through IOMan. Included by runtime.c after io_service. */
#define MAX_MODULE_FILE 0x40000U
static int program_profile(const uint8_t *m, const Q9X_ModuleInfo *info)
{
    uint32_t entry=info->exec_offset;
    return entry>=88 && !(entry&3) && entry<=info->idata_offset && info->idata_offset-entry>=24 &&
        pd32(m+entry)==0x14000006U && !pd32(m+entry+4) &&
        pd64(m+entry+8)==Q9A_PROFILE_MAGIC && pd64(m+entry+16)==Q9A_ABI_REV;
}
static void release_module_group(uint8_t *group, uint32_t size)
{ (void)Q9X_ArenaFree(arena,group,size); }
static int sticky_module(const Q9X_ModDirEntry *entry)
{ return (entry->info.attributes&0x40) && !(init_config.compat&1); }
static int32_t module_links(const Q9X_ModDirEntry *entry)
{ return (int32_t)entry->link_count-sticky_debit[entry-modules]; }
static void retire_boot_program(Q9X_ModDirEntry *entry)
{
    unsigned int slot=(unsigned int)(entry-modules);
    sticky_debit[slot]=module_pins[slot]=0; retained_module_links[slot]=0;
    memset(entry,0,sizeof(*entry)); directory.count--;
}
static int group_idle(uint8_t *group, int pressure)
{
    for (unsigned int i=0;i<MAX_MODULES;i++) if (modules[i].module && modules[i].group==group) {
        if (modules[i].link_count || module_pins[i]) return 0;
        if (!pressure && sticky_module(&modules[i]) && !sticky_debit[i]) return 0;
    }
    return 1;
}
static void drop_group(uint8_t *group, uint32_t size)
{
    for (unsigned int i=0;i<MAX_MODULES;i++)
        if (modules[i].module && modules[i].group==group) retire_boot_program(&modules[i]);
    release_module_group(group,size);
}
static int reclaim_modules(void)
{
    int reclaimed=0;
    for (unsigned int i=0;i<MAX_MODULES;i++) if (modules[i].module && modules[i].group &&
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
    if (!sticky_module(entry) || entry->link_count || sticky_debit[entry-modules]) return Q9_ERR_MODBSY;
    sticky_debit[entry-modules]=1;
    if (entry->group) {
        if (group_idle(entry->group,0)) drop_group(entry->group,entry->group_size);
    } else if (entry->info.type==Q9X_MT_PROGRAM) retire_boot_program(entry);
    return 0;
}
static uint32_t module_link_error(const Q9X_ModDirEntry *entry)
{
    if (!(entry->info.attributes&0x80) && entry->link_count) return Q9_ERR_MODBSY;
    uint32_t owner=read32(entry->module+8), access=pd16(entry->module+16), caller=current?current->owner:0;
    unsigned int shift=caller==owner ? 0 : (caller>>16)==(owner>>16) ? 4:8;
    if (!superuser(caller) && !(access&(1U<<shift))) return Q9_ERR_PERMIT;
    return entry->link_count==UINT16_MAX?Q9_ERR_MODBSY:0;
}
static uint32_t link_module(Q9X_ModDirEntry *entry)
{
    uint32_t error=module_link_error(entry);
    return error?error:Q9X_ModDirLinkEntry(&directory,entry);
}
static Q9X_ModDirEntry *module_at_index(uint64_t index)
{
    for (unsigned int i=0;i<MAX_MODULES;i++) if (modules[i].module) {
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
    struct q9a_io_request io_req={.pid=current->pid,.service=Q9A_I_OPEN,.buffer=(uintptr_t)name,.argument=mode?mode:4};
    int64_t opened=io_service(&io_req);
    if (opened<0) return (uint32_t)-opened;
    uint32_t path=(uint32_t)opened, error=0;
    void *temporary=0,*allocation=0; size_t temporary_size=0, allocation_size=0;
    io_req=(struct q9a_io_request){.pid=current->pid,.service=Q9A_I_GETSTT,.path=path,.argument=2};
    int64_t size=io_service(&io_req);
    if (size<0) error=(uint32_t)-size;
    else if (size<92 || size>MAX_MODULE_FILE) error=Q9_ERR_BMID;
    if (!error) {
        temporary_size=(size_t)size;
        error=module_alloc(&temporary_size,&temporary);
    }
    for (uint32_t done=0;!error && done<(uint32_t)size;) {
        uint32_t count=(uint32_t)size-done; if(count>4096) count=4096;
        io_req=(struct q9a_io_request){.pid=current->pid,.service=Q9A_I_READ,.path=path,
            .buffer=(uintptr_t)temporary+done,.count=count};
        int64_t n=io_service(&io_req);
        if (n<=0 || n>count) { error=n<0?(uint32_t)-n:Q9_ERR_BMID; break; }
        done+=(uint32_t)n;
    }
    io_req=(struct q9a_io_request){.pid=current->pid,.service=Q9A_I_CLOSE,.path=path};
    int64_t closed=io_service(&io_req);
    if (!error && closed<0) error=(uint32_t)-closed;
    struct candidate { uint32_t source, destination; Q9X_ModuleInfo info; Q9X_ModDirEntry *entry; } candidates[MAX_MODULES];
    uint32_t count=0, total=0, new_count=0;
    for (uint32_t offset=0;!error && offset<(uint32_t)size;) {
        if (count==MAX_MODULES) { error=Q9_ERR_DIRFUL; break; }
        struct candidate *candidate=&candidates[count];
        const uint8_t *m=(const uint8_t *)temporary+offset;
        enum Q9X_ModuleError valid=Q9X_ValidateModule(m,(uint32_t)size-offset,&candidate->info);
        if (valid!=Q9X_MODULE_OK) { error=valid==Q9X_MODULE_BAD_PARITY?Q9_ERR_BMHP:Q9_ERR_BMID; break; }
        Q9X_ModuleInfo *info=&candidate->info;
        if (!q9a_module_integrity(m,info->size)) { error=Q9_ERR_BMCRC; break; }
        if (pd32(m+0x18) || pd32(m+0x1c) || pd32(m+0x20) || info->data_size>0x100000 ||
            (info->type!=Q9X_MT_PROGRAM && info->type!=Q9X_MT_DATA)) { error=Q9_ERR_NEMOD; break; }
        if (info->type==Q9X_MT_PROGRAM && (info->language!=1 || (info->attributes&Q9X_MA_SUPSTAT) ||
            !q9a_data_valid(m,info) || !program_profile(m,info) || info->stack_size<4096 || info->stack_size>65536)) {
            error=Q9_ERR_NEMOD; break;
        }
        if (info->type==Q9X_MT_DATA && (info->stack_size || info->idata_offset || info->idref_offset || info->data_bias)) {
            error=Q9_ERR_BMID; break;
        }
        candidate->source=offset; candidate->destination=total; candidate->entry=0;
        /* Reuse a resident module of this name/type, including a newer revision. */
        (void)Q9X_ModDirFind(&directory,(const char *)m+info->name_offset,info->type,&candidate->entry);
        for (uint32_t j=0;j<count;j++) {
            const uint8_t *previous=(const uint8_t *)temporary+candidates[j].source;
            if (info->type==candidates[j].info.type && same_module_name((const char *)m+info->name_offset,
                (const char *)previous+candidates[j].info.name_offset)) { error=Q9_ERR_KWNMOD; break; }
        }
        if(error) break;
        if (!candidate->entry) { new_count++; total+=(info->size+4095U)&~4095U; }
        offset+=info->size; count++;
    }
    /* A resident first module cannot own a second allocation as its load group. */
    if (!error && new_count && candidates[0].entry) error=Q9_ERR_MODBSY;
    for (uint32_t i=0;i<count;i++) if(candidates[i].entry) module_pins[candidates[i].entry-modules]=1;
    if (!error && new_count>MAX_MODULES-directory.count) {
        (void)reclaim_modules();
        if (new_count>MAX_MODULES-directory.count) error=Q9_ERR_DIRFUL;
    }
    /* Check linkability before changing the directory. */
    if (!error) {
        Q9X_ModDirEntry candidate={.module=(const uint8_t *)temporary,.info=candidates[0].info};
        error=module_link_error(candidates[0].entry?candidates[0].entry:&candidate);
    }
    if (!error && total) {
        allocation_size=(size_t)total+4095;
        error=module_alloc(&allocation_size,&allocation);
    }
    if (!error) {
        uint8_t *base=(uint8_t *)(((uintptr_t)allocation+4095)&~(uintptr_t)4095);
        for (uint32_t i=0;i<count;i++) if (!candidates[i].entry) {
            const struct candidate *candidate=&candidates[i];
            uint8_t *image=base+candidate->destination;
            memcpy(image,(const uint8_t *)temporary+candidate->source,candidate->info.size);
            publish_code(image,candidate->info.size);
            error=Q9X_ModDirInsert(&directory,image,candidate->info.size,&candidates[i].entry);
            if(error) break;
            candidates[i].entry->group=allocation; candidates[i].entry->group_size=(uint32_t)allocation_size;
        }
        if (!error) { *first=candidates[0].entry; error=link_module(*first); }
    }
    if(!error && mark_sticky) for(uint32_t i=0;i<count;i++)
        candidates[i].entry->info.attributes|=0x40;
    memset(module_pins,0,sizeof(module_pins));
    if (error && allocation) {
        for (unsigned int i=0;i<MAX_MODULES;i++) if(modules[i].module && modules[i].group==allocation) {
            retire_boot_program(&modules[i]);
        }
        release_module_group(allocation,(uint32_t)allocation_size); *first=0;
    }
    if (error) *first=0;
    if (temporary) (void)Q9X_ArenaFree(arena,temporary,temporary_size);
    return error;
}
