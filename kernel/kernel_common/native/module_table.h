/* Module indexes stay stable; only directory-entry addresses move. */
static uint32_t reserve_module_slots(uint32_t needed)
{
    if(needed<=directory.capacity-directory.count) return 0;
    if(init_config.compat&8) return Q9_ERR_DIRFUL;
    uint32_t capacity=directory.capacity;
    while(needed>capacity-directory.count) {
        if(capacity>UINT32_MAX/2) return Q9_ERR_DIRFUL;
        capacity*=2;
    }
    size_t bytes=(size_t)capacity*(sizeof(*modules)+sizeof(*module_state));
    void *storage=0;
    uint32_t error=module_alloc(&bytes,&storage);
    if(error) return error;
    memset(storage,0,bytes);
    Q9X_ModDirEntry *entries=storage;
    struct module_state *state=(void *)(entries+capacity);
    memcpy(entries,modules,directory.capacity*sizeof(*entries));
    memcpy(state,module_state,directory.capacity*sizeof(*state));
    for(unsigned int i=0;i<process_capacity;i++) {
        struct process *p=processes[i];
        if(p && p->module) p->module=entries+(p->module-modules);
    }
    if(retired_current && retired_current->module)
        retired_current->module=entries+(retired_current->module-modules);
    void *old=module_storage;
    size_t old_size=(size_t)directory.capacity*(sizeof(*modules)+sizeof(*module_state));
    modules=entries; module_state=state; module_storage=storage;
    directory.entries=entries; directory.capacity=capacity;
    if(old) system_release(old,old_size);
    return 0;
}
