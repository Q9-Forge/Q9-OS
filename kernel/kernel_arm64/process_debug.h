/* User-process debugger. Hardware state belongs to the selected EL0 context;
 * immutable shared text is never patched, and debugger buffers stay bounded. */
#include "debug_abi.h"
#if defined(Q9A_RISCV64)
/* The RV64 QEMU port does not yet expose a hardware-trigger debugger ABI. */
struct frame *q9a_debug_restore(struct frame *frame) { return frame; }
static void debug_stop(struct process *p,unsigned reason,uint64_t syndrome)
{ (void)p; (void)reason; (void)syndrome; }
static int64_t debug_service(uintptr_t pointer,uint64_t size)
{ (void)pointer; (void)size; return -(int64_t)Q9_ERR_UNKSVC; }
#else
_Static_assert(__builtin_offsetof(struct frame,fpcr)==sizeof(struct q9a_debug_registers),"debug general-register prefix ABI");
static unsigned debug_capacity(void)
{
    uint64_t feature;
    __asm__ volatile("mrs %0,id_aa64dfr0_el1":"=r"(feature));
    if(!(feature&15) || (feature&15)==15) return 0;
    unsigned count=(unsigned)((feature>>12)&15)+1;
    return count<Q9A_DEBUG_BREAKPOINTS?count:Q9A_DEBUG_BREAKPOINTS;
}
/* Called on every return path, including timer context switches and EL1 idle. */
struct frame *q9a_debug_restore(struct frame *frame)
{
    static unsigned hardware_active;
    int active=!(frame->pstate&15) && current && current->debugger && !current->debug_stopped;
    if(!active && !hardware_active) return frame;
    unsigned count=debug_capacity();
    if(!count) return frame;
    hardware_active=(unsigned)active;
    __asm__ volatile("msr oslar_el1,xzr":::"memory");
    uint64_t control=active ? UINT64_C(1)<<15 : 0;
    if(active && current->debug_step) { control|=1;frame->pstate|=UINT64_C(1)<<21; }
    else frame->pstate&=~(UINT64_C(1)<<21);
    if(active) frame->pstate&=~(UINT64_C(1)<<9); /* permit EL0 debug exceptions */
#define DEBUG_SLOT(n) do { if(count>n) { \
    uint64_t address=active && !current->debug_skip?current->debug_breakpoints[n]:0; \
    uint64_t enabled=address?0x1e5:0; \
    __asm__ volatile("msr dbgbcr" #n "_el1,xzr; msr dbgbvr" #n "_el1,%0; msr dbgbcr" #n "_el1,%1"::"r"(address),"r"(enabled):"memory"); \
} } while(0)
    DEBUG_SLOT(0);DEBUG_SLOT(1);DEBUG_SLOT(2);DEBUG_SLOT(3);
#undef DEBUG_SLOT
    __asm__ volatile("msr mdscr_el1,%0; isb"::"r"(control):"memory");
    return frame;
}
static void debug_stop(struct process *p,unsigned reason,uint64_t syndrome)
{
    p->debug_reason=reason;p->debug_syndrome=syndrome;p->debug_stopped=1;
    p->debug_step=p->debug_skip=p->debug_continue=p->debug_syscall=0;
    p->debug_far=0;
    if(reason==Q9DBG_FAULT) __asm__ volatile("mrs %0,far_el1":"=r"(p->debug_far));
    p->frame.pstate&=~(UINT64_C(1)<<21);
    p->debug_saved_state=p->state;
    set_state(p,Q9A_SUSPENDED);
}
static int debug_range(const struct process *p,uintptr_t address,size_t size,int write)
{
    if(inside(address,size,(uintptr_t)p->data,p->data_size) ||
       inside(address,size,(uintptr_t)p->stack,p->stack_size)) return 1;
    for(unsigned i=0;i<Q9A_MAX_MEMORY_BLOCKS;i++) if(p->blocks[i].address &&
        inside(address,size,(uintptr_t)p->blocks[i].address,p->blocks[i].size)) return 1;
    return !write && inside(address,size,(uintptr_t)p->image,p->image_size);
}
static int64_t debug_service(uintptr_t pointer,uint64_t size)
{
    struct q9a_debug_request r;
    if(size!=sizeof(r) || !user_range((void *)pointer,sizeof(r),0)) return -225;
    memcpy(&r,(void *)pointer,sizeof(r));
    if(r.operation==Q9DBG_SPAWN) {
        char name[256];unsigned char parameters[Q9A_MAX_PARAMS];
        if(!debug_capacity()) return -208;
        if(r.pid || r.length>sizeof(parameters) ||
           !user_string(name,(const char *)(uintptr_t)r.address,sizeof(name)) ||
           (r.length && !user_range((const void *)(uintptr_t)r.buffer,r.length,0))) return -225;
        if(r.length) memcpy(parameters,(const void *)(uintptr_t)r.buffer,r.length);
        struct q9a_fork_request request={.mod_name=r.address,.params=r.buffer,.param_size=(uint32_t)r.length,.path_count=3};
        int pid=spawn(name,parameters,&request,current->pid);
        if(pid>0) { struct process *p=find_process((uint32_t)pid);p->debugger=current->pid;debug_stop(p,Q9DBG_ENTRY,0); }
        return pid;
    }
    struct process *p=find_process(r.pid);
    if(!p || p->debugger!=current->pid || p->parent!=current->pid) return -224;
    if(!superuser(current->owner) && current->owner!=p->owner) return -164;
    if(r.operation==Q9DBG_STATUS) {
        if(r.length!=sizeof(struct q9a_debug_status) || !user_range((void *)(uintptr_t)r.buffer,r.length,1)) return -225;
        struct q9a_debug_status out={.abi=Q9A_DEBUG_ABI,.pid=p->pid,.state=p->state,
            .reason=p->debug_reason,.status=p->status,.stopped=p->debug_stopped,
            .image=(uintptr_t)p->image,.image_size=p->image_size,.data=(uintptr_t)p->data,.data_size=p->data_size,
            .stack=(uintptr_t)p->stack,.stack_size=p->stack_size,.syndrome=p->debug_syndrome,.far=p->debug_far};
        memcpy(&out.registers,&p->frame,sizeof(out.registers));
        memcpy(out.breakpoints,p->debug_breakpoints,sizeof(out.breakpoints));
        memcpy((void *)(uintptr_t)r.buffer,&out,sizeof(out));return 0;
    }
    if(r.operation==Q9DBG_KILL) { if(p->state!=Q9A_ZOMBIE) end_process(p,Q9A_S_KILL);return 0; }
    if(p->state==Q9A_ZOMBIE) return -224;
    if(r.operation==Q9DBG_PAUSE) {
        if(!p->debug_stopped) debug_stop(p,Q9DBG_PAUSED,0);
        return 0;
    }
    if(!p->debug_stopped) return -250;
    switch(r.operation) {
    case Q9DBG_READ: case Q9DBG_WRITE:
        if(!r.length || r.length>Q9A_DEBUG_TRANSFER ||
           !debug_range(p,r.address,r.length,r.operation==Q9DBG_WRITE) ||
           !user_range((void *)(uintptr_t)r.buffer,r.length,r.operation==Q9DBG_READ)) return -225;
        if(r.operation==Q9DBG_READ) memcpy((void *)(uintptr_t)r.buffer,(const void *)(uintptr_t)r.address,r.length);
        else memcpy((void *)(uintptr_t)r.address,(const void *)(uintptr_t)r.buffer,r.length);
        return 0;
    case Q9DBG_REGISTER:
        if(r.address<31) p->frame.x[r.address]=r.value;
        else if(r.address==31 && !(r.value&15) && inside(r.value,0,(uintptr_t)p->stack,p->stack_size)) p->frame.sp=r.value;
        else if(r.address==32 && signal_code_address(p,r.value)) p->frame.pc=r.value;
        else return -225;
        return 0;
    case Q9DBG_BREAK:
        if(!signal_code_address(p,r.address)) return -225;
        for(unsigned i=0;i<debug_capacity();i++) if(p->debug_breakpoints[i]==r.address) return 0;
        for(unsigned i=0;i<debug_capacity();i++) if(!p->debug_breakpoints[i]) { p->debug_breakpoints[i]=r.address;return 0; }
        return -207;
    case Q9DBG_CLEAR:
        for(unsigned i=0;i<Q9A_DEBUG_BREAKPOINTS;i++) if(!r.address || p->debug_breakpoints[i]==r.address) p->debug_breakpoints[i]=0;
        return 0;
    case Q9DBG_CONTINUE: case Q9DBG_STEP: {
        unsigned saved=p->debug_saved_state;
        int blocked=saved==Q9A_SLEEPING || saved==Q9A_WAITING || saved==Q9A_READING;
        if(saved==Q9A_WAITING && collect(p,p->waiting)) saved=Q9A_READY;
        p->debug_stopped=0;p->debug_reason=0;
        p->debug_step=r.operation==Q9DBG_STEP;
        p->debug_syscall=blocked && p->debug_step;
        for(unsigned i=0;i<Q9A_DEBUG_BREAKPOINTS;i++) if(p->debug_breakpoints[i]==p->frame.pc) p->debug_skip=1;
        if(p->debug_skip) { p->debug_step=1;p->debug_continue=r.operation==Q9DBG_CONTINUE; }
        if(saved==Q9A_SLEEPING || saved==Q9A_WAITING || saved==Q9A_READING) {
            set_state(p,saved);
            if(p->signal_count && !p->signal_mask) deliver_signal(p);
        } else make_ready(p);
        return 0;
    }
    default:return -225;
    }
}
#endif
