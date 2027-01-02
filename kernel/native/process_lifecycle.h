/* Process creation, chain preparation, collection and exit. Included by runtime.c. */
/* Allocate only the new program's memory; process identity and paths stay separate. */
static int prepare_program(struct process *p, Q9X_ModDirEntry *module, const void *parameters,
                           const struct q9a_fork_request *request)
{
    if (!q9a_data_valid(module->module,&module->info)) return -(int)Q9_ERR_NEMOD;
    p->stack_size = module->info.stack_size;
    if (p->stack_size < 4096 || p->stack_size > 65536) return -(int)Q9_ERR_MEMFUL;
    uint32_t stack_size;
    if (q9_process_image_size(0, (uint32_t)p->stack_size, request->mem_size,
                              request->param_size, sizeof(struct q9a_fork_params) + 33,
                              &stack_size)) return -(int)Q9_ERR_MEMFUL;
    p->stack_size = stack_size;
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
#ifdef Q9_NATIVE_PRIVATE_PROGRAM_IMAGE
    /* RIP-relative program statics follow a private copy of the code. */
    if (module->info.data_bias) {
        uint32_t size=module->info.data_bias;
        if (size!=module->info.idata_offset || q9a_read32(module->module+size)!=size) {
            free_process_memory(p);return -(int)Q9_ERR_NEMOD;
        }
        memcpy(p->data,p->image,size);
        p->image=p->data;
        p->image_size=size;
    }
#endif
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

struct fork_start {
    Q9X_ModDirEntry *module;
    struct process *process;
    const struct q9a_fork_request *request;
    const void *parameters;
    uint32_t parent;
};

static int fork_reserve(void *context)
{
    struct fork_start *start = context;
    const struct q9a_fork_request *request = start->request;
    unsigned slot = 0;
    while (slot < process_capacity && processes[slot]) ++slot;
    if (slot == process_capacity) {
        int error = grow_process_table();
        if (error) return error;
    }
    struct process *p = system_allocate(sizeof(*p));
    if (!p) return -(int)Q9_ERR_MEMFUL;
    start->process = p;
    p->pid = slot + 1; processes[slot] = p;
    p->created_at = counter(); p->last_service = UINT64_MAX;
    struct process *source = start->parent ? find_process(start->parent) : 0;
    p->priority = request->priority ? request->priority : source ? source->priority : init_config.system_priority;
    p->owner = source ? source->owner : 0;
    p->parent = start->parent;
    set_primary(p, start->module);
    return 0;
}

static int fork_prepare(void *context)
{
    struct fork_start *start = context;
    return prepare_program(start->process, start->module, start->parameters, start->request);
}

static int fork_inherit(void *context)
{
    struct fork_start *start = context;
    return io.fork ? io.fork(io_state, start->process->pid, start->parent, 0,
                             start->request->path_count) : 0;
}

static int fork_publish(void *context)
{
    struct fork_start *start = context;
    make_ready(start->process);
    return (int)start->process->pid;
}

static void fork_discard(void *context)
{
    struct fork_start *start = context;
    if (start->process) release_process(start->process);
    (void)unlink_module(start->module);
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
    static const Q9_ProcessStart ops = {
        fork_reserve, fork_prepare, fork_inherit, fork_publish, fork_discard
    };
    struct fork_start start = {.module=module, .request=request, .parameters=parameters, .parent=parent};
    return q9_process_start(&ops, &start);
}

static struct process *finished_child(const struct process *parent, uint32_t wanted)
{
    for(struct process *child=first_in_queue(Q9A_ZOMBIE);child;child=next_in_queue(child))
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

static void *reap_child_at(void *context, unsigned slot, Q9_Child *out)
{
    struct process *const *slots = context;
    struct process *p = slots[slot];
    if (!p || !p->state) return 0;
    *out = (Q9_Child){p->pid, p->parent, p->state == Q9A_ZOMBIE};
    return p;
}

static void reap_orphan(void *context, void *record)
{
    (void)context;
    struct process *p = record;
    p->parent = 0;
    p->exit_signal = 0;
}

static void reap_orphan_zombie(void *context, void *record)
{
    (void)context;
    release_process(record);
}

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
    if (io.exit) io.exit(io_state, p->pid);
    set_state(p,Q9A_ZOMBIE);
    p->status = status;
    /* F$Exit releases only the primary module reference. Explicit F$Link/F$Load
       references belong to the module directory and survive process death. */
    (void)unlink_module(p->module);
    free_process_memory(p);
    const Q9_ProcessFamily family = {
        process_capacity, processes, reap_child_at, reap_orphan, reap_orphan_zombie
    };
    q9_process_orphan_children(&family, p->pid);
    if (p->pid == 1) {
        if (status) q9a_puts("Q9: initial program failed\r\n");
        q9a_power(0x84000008);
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

