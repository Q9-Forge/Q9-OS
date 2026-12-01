/* Arena-backed process/PID storage and private-memory cleanup. */
static uint32_t module_alloc(size_t *,void **);
static void *system_allocate(size_t size)
{
    void *block=0;
    if(module_alloc(&size,&block)) return 0;
    memset(block,0,size); return block;
}
static void system_release(void *block, size_t size)
{ (void)Q9X_ArenaFree(arena,block,size); }
static int grow_process_table(void)
{
    if(process_capacity && (init_config.compat&8)) return -(int)Q9_ERR_PRCFUL;
    unsigned int count=process_capacity ? process_capacity*2 : init_config.procs;
    if(count>UINT16_MAX) count=UINT16_MAX;
    if(count<=process_capacity) return -(int)Q9_ERR_PRCFUL;
    struct process **table=system_allocate(count*sizeof(*table));
    if(!table) return -(int)Q9_ERR_MEMFUL;
    if(processes) {
        memcpy(table,processes,process_capacity*sizeof(*table));
        system_release(processes,process_capacity*sizeof(*table));
    }
    processes=table; process_capacity=count; return 0;
}

static void discard_module_file(struct process *);
static void free_process_memory(struct process *p)
{
    discard_module_file(p);
    for (unsigned int i=0;i<Q9A_MAX_MEMORY_BLOCKS;i++) if (p->blocks[i].address) {
        (void)Q9X_ArenaFree(arena,p->blocks[i].address,p->blocks[i].size);
        p->blocks[i]=(struct user_block){0};
    }
    if (p->stack) Q9X_ArenaFree(arena, p->stack, p->stack_size);
    if (p->data_allocation) Q9X_ArenaFree(arena, p->data_allocation, p->data_allocation_size);
    p->stack=0;p->data_allocation=0;p->data=0;p->image=0;
    p->stack_size=p->data_allocation_size=p->data_size=p->image_size=0;
}
static void release_process(struct process *p)
{
    free_process_memory(p);
    set_state(p,0);
    processes[p->pid-1]=0;
    /* An exit syscall still uses its descriptor until it reaches schedule(). */
    if(p==current) retired_current=p;
    else system_release(p,sizeof(*p));
}

