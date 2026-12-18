/* Signal queues, intercept frames and interrupted I/O. Included by runtime.c. */
/* All return contexts are kernel-owned, including NZCV and the private data base. */
static int signal_code_address(const struct process *p, uintptr_t address)
{
    return !(address & 3) && p->module->info.idata_offset >= 92 &&
        inside(address, 4, (uintptr_t)p->image + 88, p->module->info.idata_offset - 88);
}
static uint32_t pending_deadly(const struct process *p)
{
    for (uint32_t i=0;i<p->signal_count;i++)
        if (p->signals[(p->signal_head+i)%MAX_SIGNALS] < 32) return p->signals[(p->signal_head+i)%MAX_SIGNALS];
    return 0;
}
static void deliver_signal(struct process *p)
{
    if (p->debug_stopped || p->signal_mask || !p->signal_count || p->signal_depth == MAX_INTERCEPT_DEPTH) return;
    uint32_t code=p->signals[p->signal_head];
#ifdef Q9_NATIVE_STACK_RETURN
    const uintptr_t alignment_mask=7;
#else
    const uintptr_t alignment_mask=15;
#endif
    if (!p->intercept || !inside(p->frame.sp, 0, (uintptr_t)p->stack+512, p->stack_size-512) || (p->frame.sp & alignment_mask)) {
        end_process(p,code); return;
    }
    struct intercept_context *saved=&p->intercepts[p->signal_depth++];
    *saved=(struct intercept_context){.frame=p->frame,.request=p->io_request,.state=p->state,
        .pending=p->io_pending,.legacy=p->io_legacy,.events=p->read_events};
    p->signal_head=(p->signal_head+1)%MAX_SIGNALS; p->signal_count--; p->signal_mask++;
    p->frame.pc=p->intercept; p->frame.x[0]=code; p->frame.x[1]=p->signal_count;
    p->frame.x[28]=p->intercept_data; p->frame.x[30]=p->intercept_return;
#ifdef Q9_NATIVE_STACK_RETURN
    p->frame.sp=(p->frame.sp & ~UINT64_C(15))-8;
    *(uint64_t *)(uintptr_t)p->frame.sp=p->intercept_return;
#endif
    p->io_pending=p->read_events=0;
    if (p->state!=Q9A_RUNNING) make_ready(p);
}
static void interrupt_reads(struct process *p, uint32_t code)
{
    if (io.cancel) io.cancel(io_state,p->pid);
    discard_module_file(p);
    if (p->state==Q9A_READING || p->io_pending==2 || (p->debug_stopped && p->debug_saved_state==Q9A_READING)) {
        if(p->io_pending==2) p->frame.pc+=4;
        p->frame.x[0]=(uint64_t)(int64_t)(p->io_legacy ? -1 : -233);
        p->frame.x[1]=code; p->io_pending=p->read_events=0;
        if(p->debug_stopped) p->debug_saved_state=Q9A_READY;else make_ready(p);
    }
    for (uint32_t i=0;i<p->signal_depth;i++) {
        struct intercept_context *saved=&p->intercepts[i];
        if (saved->state==Q9A_READING || saved->pending==2) {
            if(saved->pending==2) saved->frame.pc+=4;
            saved->frame.x[0]=(uint64_t)(int64_t)(saved->legacy ? -1 : -233);
            saved->frame.x[1]=code; saved->pending=saved->events=0; saved->state=Q9A_RUNNING;
        }
    }
}
static void cancel_block_reads(struct process *p, const Q9_MemoryBlock *block)
{
    int cancelled=0;
    for (unsigned int i=0;i<p->signal_depth;i++) {
        struct intercept_context *saved=&p->intercepts[i];
        if (!saved->pending || !saved->request.count ||
            !inside(saved->request.buffer,(size_t)saved->request.count,(uintptr_t)block->address,block->size)) continue;
        if (!cancelled) { io.cancel(io_state,p->pid);discard_module_file(p);cancelled=1; }
        if(saved->pending==2) saved->frame.pc+=4;
        saved->frame.x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_BPADDR;
        saved->frame.x[1]=0; saved->pending=saved->events=0; saved->state=Q9A_RUNNING;
    }
}

static int queue_signal(struct process *p, uint32_t code)
{
    if (code==Q9A_S_KILL) { end_process(p,code); return 0; }
    if (code==Q9A_S_WAKE) {
        if(p->debug_stopped && p->debug_saved_state==Q9A_SLEEPING) {
            p->frame.x[0]=0;p->frame.x[1]=code;p->debug_saved_state=Q9A_READY;return 0;
        }
        if (p->state==Q9A_SLEEPING) {
            p->frame.x[0]=0; p->frame.x[1]=code; make_ready(p);
        } else if (p->state==Q9A_SUSPENDED) make_ready(p);
        return 0;
    }
    uint32_t capacity=init_config.max_signals;
    if (p->signal_count>=capacity || (code>=32 && p->signal_count==capacity-1 && !pending_deadly(p))) return -233;
    p->signals[(p->signal_head+p->signal_count++)%MAX_SIGNALS]=code;
    if (code<32) interrupt_reads(p,code);
    if(p->debug_stopped) {
        if(code<32 && (p->debug_saved_state==Q9A_SLEEPING || p->debug_saved_state==Q9A_WAITING)) {
            p->frame.x[0]=(uint64_t)(int64_t)(p->debug_saved_state==Q9A_WAITING && p->wait_id?-233:0);
            p->frame.x[1]=code;p->frame.x[2]=p->debug_saved_state==Q9A_WAITING?wait_remaining(p):0;
            p->debug_saved_state=Q9A_READY;
        }
        return 0;
    }
    if (p->state==Q9A_SLEEPING || p->state==Q9A_WAITING) {
        p->frame.x[0]=(uint64_t)(int64_t)(p->state==Q9A_WAITING && p->wait_id ? -233 : 0);
        p->frame.x[1]=(p->state==Q9A_SLEEPING || p->wait_id) ? code : 0;
        p->frame.x[2]=p->state==Q9A_WAITING ? wait_remaining(p) : 0;
        make_ready(p);
    } else if (p->state==Q9A_SUSPENDED) make_ready(p);
    /* A non-deadly signal runs the intercept with the read suspended. */
    if (p->state==Q9A_READING && !p->signal_mask) deliver_signal(p);
    return 0;
}
static int send_signal(struct process *p, uint32_t code)
{
    if (!superuser(current->owner) && current->owner!=p->owner) return -164;
    return queue_signal(p,code);
}
static uint32_t keyboard_signal(int64_t result)
{ return result==Q9A_IO_INTR ? Q9A_S_INT : result==Q9A_IO_QUIT ? Q9A_S_QUIT : 0; }
static int suspended_read(const struct process *p)
{
    for (uint32_t i=0;i<p->signal_depth;i++)
        if (p->intercepts[i].state==Q9A_READING) return 1;
    return 0;
}
