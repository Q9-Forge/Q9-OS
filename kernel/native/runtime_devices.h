/* Boot-time module callbacks and IOMan/ticker attachment. Included by runtime.c. */
/* Attachment checks share one validator instead of expanding at each call. */
static __attribute__((noinline)) int ticker_function(uintptr_t address, const Q9X_ModDirEntry *module)
{
    return q9a_module_code_address(module->module,module->info.size,address);
}

static int link_io_module(void *context, const char *name, unsigned int type, struct q9a_module_view *view)
{
    (void)context;
    Q9X_ModDirEntry *m;
    if (Q9X_ModDirFind(&directory, name, (uint16_t)type, &m) != Q9_ERR_OK) {
        /* Runtime descriptor probes may fall back to a selector template. */
        if (type != Q9X_MT_DESCRIPTOR) {
            q9a_puts("Q9 "); q9a_puts(Q9A_RUNTIME_ARCH); q9a_puts(": required I/O module missing: ");
            q9a_puts(name); q9a_puts("\r\n");
        }
        return -221;
    }
    if (type != Q9X_MT_DESCRIPTOR) publish_code((uint8_t *)(uintptr_t)m->module, m->info.size);
    if (Q9X_ModDirLinkEntry(&directory, m) != Q9_ERR_OK) return -221;
    *view = (struct q9a_module_view){m->module, m->info.size, m->info.exec_offset, m->info.name_offset};
    return 0;
}
static void unlink_io_module(void *context, const struct q9a_module_view *view)
{
    (void)context;
    for (unsigned int i = 0; i < directory.capacity; i++) if (modules[i].module == view->image) {
        (void)unlink_module(&modules[i]); return;
    }
}
#include "descriptor_instance.h"
static int create_io_descriptor(void *context,const struct q9a_module_view *source,
    const struct q9a_instance_request *request,struct q9a_module_view *view)
{
    (void)context;
    size_t size=descriptor_instance_size(source,request), bytes=size;
    if(!size || size>MAX_MODULE_FILE) return -205;
    uint32_t err=reserve_module_slots(1);
    if(err) return -(int)err;
    void *allocation=0;
    err=module_alloc(&bytes,&allocation);
    if(err) return -(int)err;
    Q9X_ModDirEntry *entry=0;
    if(!descriptor_instance_build(allocation,size,source,request)) {
        release_module_group(allocation,bytes);
        return -205;
    }
    err=Q9X_ModDirInsert(&directory,allocation,size,&entry);
    if(err) {
        release_module_group(allocation,bytes);
        return -(int)err;
    }
    entry->group=allocation;
    entry->group_size=(uint32_t)bytes;
    err=Q9X_ModDirLinkEntry(&directory,entry);
    if(err) {
        drop_group(allocation,bytes);
        return -(int)err;
    }
    /* Like a boot descriptor, an instance remains discoverable with zero
       links. The attachment still releases its own link on termination. */
    module_state[entry-modules].resident=1;
    *view=(struct q9a_module_view){entry->module,entry->info.size,
                                   entry->info.exec_offset,entry->info.name_offset};
    return 0;
}
#include "drivers/low_memory.h"
static int instantiate_io_module(void *context,const struct q9a_module_view *view,
                                 uint64_t ceiling,struct q9a_native_allocation *out)
{
    (void)context;
    Q9X_ModDirEntry *m=0;
    for(unsigned i=0;i<directory.capacity;i++) if(modules[i].module==view->image) { m=&modules[i];break; }
    if(!m || !q9a_driver_profile(m->module,&m->info)) return -205;
    size_t size=(size_t)m->info.data_size+4095;void *allocation=0;
    uint32_t error=q9a_allocate_below(arena,&size,&allocation,ceiling?ceiling:UINTPTR_MAX);
    if(error) return -(int)error;
    memset(allocation,0,size);
    uintptr_t base=((uintptr_t)allocation+4095)&~(uintptr_t)4095;
    if(!q9a_data_initialize(m->module,&m->info,(void *)base,m->info.data_size,(uintptr_t)m->module,base)) {
        system_release(allocation,size);return -205;
    }
    uintptr_t code=(uintptr_t)m->module;
#ifdef Q9_NATIVE_PRIVATE_DRIVER_IMAGE
    if(m->info.idata_offset>m->info.data_size) {
        system_release(allocation,size);return -205;
    }
    code=base;
    memcpy((void *)code,m->module,m->info.idata_offset);
    publish_code((uint8_t *)code,m->info.idata_offset);
#endif
    *out=(struct q9a_native_allocation){{(void *)base,(q9a_driver_entry)(code+m->info.exec_offset)},allocation,size};
    return 0;
}
static const char *io_program(uint32_t pid)
{ struct process *p=find_process(pid);return p?p->module_name:0; }
/* An unknown process gets no privileges: group 0xFFFF is never the superuser. */
static uint32_t io_owner(uint32_t pid)
{ struct process *p=find_process(pid);return p?p->owner:0xFFFFFFFFU; }
static struct q9a_time get_wall(void);
static uint32_t io_seconds(void) { return get_wall().seconds; }
static int io_signal(uint32_t pid,uint32_t code)
{ struct process *p=find_process(pid);return p?queue_signal(p,code):-224; }
static int bind_path_services(void)
{
    Q9X_ModDirEntry *m;
    if (!init_config.ioman[0] ||
        Q9X_ModDirFind(&directory,init_config.ioman,Q9X_MT_SYSTEM,&m) != Q9_ERR_OK)
        return -(int)Q9_ERR_UNKSVC;
    if (!m->info.exec_offset) return -(int)Q9_ERR_BMID;
    void *state=system_allocate(Q9A_IO_STATE_SIZE);
    if (!state) return -(int)Q9_ERR_MEMFUL;
    if (Q9X_ModDirLinkEntry(&directory,m)!=Q9_ERR_OK) {
        system_release(state,Q9A_IO_STATE_SIZE);
        return -(int)Q9_ERR_MNF;
    }
    publish_code((uint8_t *)(uintptr_t)m->module,m->info.size);
    struct q9a_io_ops ops={0};
    struct q9a_io_dependencies deps = {.switch_fiber=q9a_switch_fiber,.counter=counter,.allocate=system_allocate, .release=system_release, .link_module = link_io_module,
        .unlink_module=unlink_io_module,.create_descriptor=create_io_descriptor,.instantiate=instantiate_io_module,.path_limit=init_config.paths,.remote_count=Q9A_REMOTE_DEVICES,
        .services={Q9A_DRIVER_ABI,0,q9a_early_putchar,system_allocate},.boot_context=q9a_boot_context(),.system_device=init_config.system_device};
    deps.services.mailbox=q9a_firmware_call;deps.send_signal=io_signal;deps.program=io_program;deps.owner=io_owner;deps.seconds=io_seconds;
    q9a_io_init init = (q9a_io_init)(uintptr_t)(m->module + m->info.exec_offset);
    if (init(state, Q9A_IO_STATE_SIZE, &deps, &ops) || ops.abi != Q9A_IO_ABI ||
        !ticker_function((uintptr_t)ops.fork, m) || !ticker_function((uintptr_t)ops.exit, m) ||
        !ticker_function((uintptr_t)ops.cancel, m) || !ticker_function((uintptr_t)ops.dispatch, m) || !ticker_function((uintptr_t)ops.poll,m) ||
        !ticker_function((uintptr_t)ops.ready,m) || !ticker_function((uintptr_t)ops.interrupt,m) || !ticker_function((uintptr_t)ops.abandon,m) ||
        !ticker_function((uintptr_t)ops.diagnostic,m) || !ticker_function((uintptr_t)ops.control,m)) {
        system_release(state,Q9A_IO_STATE_SIZE);
        (void)Q9X_ModDirUnlink(&directory,m);
        return -(int)Q9_ERR_BMID;
    }
    /* Processes created before registration have no inherited paths. */
    for (unsigned i=0;i<process_capacity;i++) {
        struct process *p=processes[i];
        if (!p || p->state==Q9A_ZOMBIE) continue;
        int error=ops.fork(state,p->pid,0,init_config.system_device,0);
        if (error) {
            for (unsigned j=0;j<i;j++)
                if (processes[j] && processes[j]->state!=Q9A_ZOMBIE)
                    ops.exit(state,processes[j]->pid);
            system_release(state,Q9A_IO_STATE_SIZE);
            (void)Q9X_ModDirUnlink(&directory,m);
            return error;
        }
    }
    io_state=state;
    io=ops;
    q9a_set_console(io.diagnostic,io_state);
    return 0;
}

static void start_ticker(void)
{
    Q9X_ModDirEntry *module;
    if (Q9X_ModDirFind(&directory, init_config.ticker, Q9X_MT_SYSTEM, &module) != Q9_ERR_OK) {
        q9a_puts("Q9 " Q9A_RUNTIME_ARCH ": required ticker "); q9a_puts(init_config.ticker); q9a_puts(" not found\r\n"); q9a_kernel_fault();
    }
    if (!module->info.exec_offset) q9a_kernel_fault();
    q9a_ticker_init init = (q9a_ticker_init)(uintptr_t)(module->module + module->info.exec_offset);
    publish_code((uint8_t *)(uintptr_t)module->module, module->info.size);
    if (init(init_config.ticks_per_second, &ticker) || ticker.abi != Q9A_TICKER_ABI || !ticker.period ||
        ticker.interrupt_id >= 1020 ||
        !ticker_function((uintptr_t)ticker.acknowledge, module) ||
        !ticker_function((uintptr_t)ticker.complete, module) ||
        !ticker_function((uintptr_t)ticker.arm, module) ||
        !ticker_function((uintptr_t)ticker.stop, module) ||
        Q9X_ModDirLinkEntry(&directory, module) != Q9_ERR_OK) q9a_kernel_fault();
    uint64_t now = counter();
    clock_ticks = (now - boot_counter) / (counter_frequency / 100);
    tick_deadline = now + ticker.period;
    ticker.arm(tick_deadline);
}

/* RTC supplies cold-start time; subsequent reads use the monotonic ticker. */
