/* Process creation, chain preparation, collection and exit. Included by runtime.c. */
/* Allocate only the new program's memory; process identity and paths stay separate. */
static int prepare_program(struct process *p, Q9X_ModDirEntry *module, const void *parameters,
                           const struct q9a_fork_request *request)
{
    if (!q9a_data_valid(module->module,&module->info)) return -(int)Q9_ERR_NEMOD;
    p->stack_size = module->info.stack_size;
    if (p->stack_size < 4096 || p->stack_size > 65536) return -(int)Q9_ERR_MEMFUL;
    p->stack_size += request->mem_size + request->param_size + sizeof(struct q9a_fork_params) + 33;
    if (module_alloc(&p->stack_size, &p->stack) != Q9_ERR_OK) return -(int)Q9_ERR_MEMFUL;
    if (module->info.data_size > Q9A_MAX_MODULE_DATA || module->info.size > MAX_MODULE_FILE) {
        free_process_memory(p); return -(int)Q9_ERR_MEMFUL;
    }
    p->image=(uint8_t *)(uintptr_t)module->module;p->image_size=module->info.size;
    p->data_size=module->info.data_size;
    if (p->data_size) {
        p->data_allocation_size=p->data_size+4095;
        if (module_alloc(&p->data_allocation_size,&p->data_allocation)!=Q9_ERR_OK) { free_process_memory(p);return -(int)Q9_ERR_MEMFUL; }
        p->data=(void *)(((uintptr_t)p->data_allocation+4095)&~(uintptr_t)4095);
    }
    if (!q9a_data_initialize(module->module,&module->info,p->data,(uint32_t)p->data_size,(uintptr_t)p->image,(uintptr_t)p->data)) { free_process_memory(p);return -(int)Q9_ERR_MEMFUL; }
    publish_code(p->image,p->image_size);
    memset(p->stack, 0, p->stack_size);
    memset(&p->frame,0,sizeof(p->frame));
    p->frame.pc = (uintptr_t)p->image + module->info.exec_offset;
    uintptr_t top = ((uintptr_t)p->stack + p->stack_size) & ~(uintptr_t)15;
    struct q9a_fork_params *startup_info = (void *)(top-sizeof(*startup_info));
    char *args = (void *)(((uintptr_t)startup_info-request->param_size-1)&~(uintptr_t)15);
    if (request->param_size) memcpy(args, parameters, request->param_size);
    args[request->param_size] = 0; /* C compatibility terminator, outside param_size. */
    *startup_info = (struct q9a_fork_params){.proc_id=p->pid,.owner=p->owner,.priority=p->priority,
        .path_count=request->path_count,.param_size=request->param_size,
        .mem_size=(uint32_t)(p->stack_size+p->data_allocation_size),.params=(uintptr_t)args,
        .mem_end=top,.mod_head=(uintptr_t)p->image};
    p->frame.sp = (uintptr_t)args;
    p->frame.pstate = q9k64_initial_user_status();
    p->frame.x[0] = (uintptr_t)startup_info;
    p->frame.x[28]=(uintptr_t)p->data+module->info.data_bias;
#if Q9_NATIVE_SECONDARY_BIAS
    p->frame.x[9]=(uintptr_t)p->data+q9a_read32(module->module+0x48);
#endif
    return 0;
}

static void set_primary(struct process *p, Q9X_ModDirEntry *module)
{
    p->module=module; p->module_address=(uintptr_t)module->module;
    memset(p->module_name,0,sizeof(p->module_name));
    const char *name=Q9X_ModDirName(module);
    for (unsigned int i=0;i<sizeof(p->module_name)-1 && name[i];i++) p->module_name[i]=name[i];
}

static int spawn_image(Q9X_ModDirEntry *module, const void *parameters, const struct q9a_fork_request *request, uint32_t parent)
{
    unsigned int slot=0;
    while(slot<process_capacity && processes[slot]) slot++;
    if(slot==process_capacity) { int error=grow_process_table(); if(error) return error; }
    struct process *p=system_allocate(sizeof(*p));
    if(!p) return -(int)Q9_ERR_MEMFUL;
    p->pid=slot+1; processes[slot]=p;
    p->created_at=counter(); p->last_service=UINT64_MAX;
    struct process *source=parent?find_process(parent):0;
    p->priority=request->priority?request->priority:source?source->priority:init_config.system_priority;
    p->owner=source?source->owner:0; p->parent=parent;
    set_primary(p,module);
    struct q9a_fork_request initial=*request;
    if (!parent) initial.path_count=3;
    int error=prepare_program(p,module,parameters,&initial);
    if (error) { release_process(p); return error; }
    error=io.fork(io_state,p->pid,parent,parent?0:startup[2],parent?request->path_count:0);
    if (error) { release_process(p); return error; }
    if (!parent) {
        for (unsigned int path=0;path<3;path++) {
            struct q9a_io_request open={.service=Q9A_I_OPEN,.pid=p->pid,
                .buffer=(uintptr_t)startup[3],.argument=path?2:1};
            if (io_service(&open)!=(int64_t)path) {
                q9a_puts("Q9 " Q9A_RUNTIME_ARCH ": invalid console descriptor or attachment\r\n");
                io.exit(io_state,p->pid); release_process(p); return -1;
            }
        }
    }
    make_ready(p);
    return (int)p->pid;
}

static uint32_t find_program(const char *name, int allow_disk, Q9X_ModDirEntry **module)
{
    int explicit_path=0;
    for (const char *p=name;*p;p++) if (*p=='/') explicit_path=1;
    uint32_t error;
    if(current && current->module_file && current->module_file->token==current->service_token)
        error=load_module_file(name,4,module);
    else {
        error=explicit_path?Q9_ERR_MNF:Q9X_ModDirFind(&directory,name,Q9X_MT_PROGRAM,module);
        if(!error) error=link_module(*module);
        else if(allow_disk) error=load_module_file(name,4,module);
    }
    if (!error && (*module)->info.type!=Q9X_MT_PROGRAM) {
        (void)unlink_module(*module); *module=0; error=Q9_ERR_NEMOD;
    }
    return error;
}

/* Fork transfers one resident/load link into the child's primary module reference. */
static int spawn(const char *name, const void *parameters, const struct q9a_fork_request *request, uint32_t parent)
{
    Q9X_ModDirEntry *module=0;
    uint32_t error=find_program(name,parent!=0,&module);
    if (error) return -(int)error;
    int result=spawn_image(module,parameters,request,parent);
    if(result<0) (void)unlink_module(module);
    return result;
}

static struct process *finished_child(const struct process *parent, uint32_t wanted)
{
    for(struct process *child=process_queues[Q9A_ZOMBIE].head;child;child=child->queue_next)
        if(child->parent==parent->pid && (!wanted || wanted==child->pid)) return child;
    return 0;
}

static uint64_t wait_remaining(const struct process *p)
{
    if (p->wait_ticks <= 1) return p->wait_ticks;
    if (p->wait_deadline == UINT64_MAX) return 0x80000000U;
    uint64_t left = p->wait_deadline > ticks() ? p->wait_deadline - ticks() : 0;
    return p->wait_ticks & 0x80000000U ? 0x80000000U | (left * 256 / 100) : left;
}
static int collect(struct process *parent, uint32_t wanted)
{
    struct process *child = finished_child(parent, wanted);
    if (!child) return 0;
    parent->frame.x[0] = child->pid;
    parent->frame.x[1] = child->status;
    parent->frame.x[2] = wait_remaining(parent);
    release_process(child);
    return 1;
}

static int queue_signal(struct process *p, uint32_t code);

static void end_process(struct process *p, uint32_t status)
{
    /* A dead debugger must not strand stopped or running debug targets. */
    for(unsigned i=0;i<process_capacity;i++) {
        struct process *child=processes[i];
        if(child && child->debugger==p->pid) {
            child->debugger=0;child->parent=0;
            if(child->state==Q9A_ZOMBIE) release_process(child);
            else end_process(child,Q9A_S_KILL);
        }
    }
    p->debug_stopped=p->debug_step=p->debug_skip=0;
    io.exit(io_state, p->pid);
    set_state(p,Q9A_ZOMBIE);
    p->status = status;
    /* F$Exit releases only the primary module reference. Explicit F$Link/F$Load
       references belong to the module directory and survive process death. */
    (void)unlink_module(p->module);
    free_process_memory(p);
    /* Surviving children become parentless; dead children need no waiter. */
    for (unsigned int i = 0; i < process_capacity; i++) {
        struct process *child = processes[i];
        if(!child) continue;
        if (child->state && child->parent == p->pid) {
            if (child->state == Q9A_ZOMBIE) release_process(child);
            else { child->parent = 0; child->exit_signal = 0; }
        }
    }
    if (p->pid == 1) {
        q9a_puts("Shell exited. Shutting down.\r\n"); q9a_power(0x84000008);
    }
    struct process *parent = find_process(p->parent);
    if (!parent) { release_process(p); return; }
    uint32_t exit_signal=p->exit_signal;
    if (parent->state == Q9A_WAITING && collect(parent, parent->waiting))
        make_ready(parent);
    else if (parent && parent->state == Q9A_READING && parent->read_events == Q9A_READ_NOTIFY_CHILD) {
        if(parent->io_pending==2) { io.cancel(io_state,parent->pid);parent->frame.pc+=4; }
        parent->frame.x[0] = (uint64_t)(int64_t)Q9A_READ_CHILD;
        parent->read_events = 0; parent->io_pending = 0; make_ready(parent);
    }
    if (exit_signal) (void)queue_signal(parent,exit_signal);
}

