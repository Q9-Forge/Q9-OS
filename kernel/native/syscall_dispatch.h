/* EL0 exception handling and native service dispatch. Included by runtime.c. */
static void fault_number(uint64_t value, unsigned base, unsigned width)
{
    static const char digits[] = "0123456789ABCDEF";
    char number[21], *start=number+sizeof(number)-1;
    *start=0;
    do {
        *--start=digits[value%base];
        value/=base;
        if (width) --width;
    } while (value || width);
    q9a_puts(start);
}

static void report_process_fault(const struct process *process, uint64_t pc, uint32_t code)
{
    char name[sizeof(process->module_name)];
    unsigned i=0;
    for (;i+1<sizeof(name) && process->module_name[i];++i) {
        unsigned char c=(unsigned char)process->module_name[i];
        name[i]=c>=32 && c<127 ? (char)c : '?';
    }
    name[i]=0;
    q9a_puts("Q9 " Q9A_RUNTIME_ARCH ": process fault at 0x");
    fault_number(pc,16,16);
    q9a_puts(": ");
    q9a_puts(i ? name : "<unnamed>");
    q9a_puts(" (PID ");
    fault_number(process->pid,10,1);
    q9a_puts("), ");
    q9a_puts(q9k64_fault_reason(code));
    q9a_puts(" (code 0x");
    fault_number(code,16,2);
    q9a_puts(")\r\n");
}

struct frame *q9a_exception(struct frame *frame, uint64_t syndrome)
{
    uint64_t entered_at = counter();
    uint32_t entered_pid = current->pid;
    current->user_cycles += entered_at - resumed_at;
    int retry=current->io_pending==2;
    if(retry) { current->last_service=frame->x[8];current->service_token=current->io_request.token;current->io_pending=0; }
    if (q9k64_is_syscall(syndrome) && !retry) {
        current->calls++;current->service_token=current->calls; current->last_service = frame->x[8];
        if (frame->x[8] == Q9A_READ || frame->x[8] == Q9A_WRITE || (frame->x[8] >= Q9A_I_ATTACH && frame->x[8] <= Q9A_I_CLOSE)) current->io_calls++;
    }
    struct frame original=*frame;
    current->frame = original;
    set_state(current,Q9A_RUNNING);
    struct frame *f = &current->frame;
    uint64_t operation = f->x[8], a = f->x[0], b = f->x[1];
    int reschedule = operation == Q9A_YIELD;
    f->x[0] = (uint64_t)-1;
    if (!q9k64_is_syscall(syndrome) && current->debugger) {
        unsigned ec=q9k64_fault_code(syndrome);
        current->frame=original;
        if(ec==0x32 && current->debug_continue) {
            current->debug_continue=current->debug_skip=current->debug_step=current->debug_syscall=0;
            current->frame.pstate&=~(UINT64_C(1)<<21);
            make_ready(current);return schedule();
        }
        debug_stop(current,ec==0x30 || ec==0x3c?Q9DBG_BREAKPOINT:ec==0x32?Q9DBG_STEPPED:Q9DBG_FAULT,syndrome);
        return schedule();
    }
    if (!q9k64_is_syscall(syndrome)) {
        uint32_t code=q9k64_fault_code(syndrome);
        report_process_fault(current,f->pc,code);
        end_process(current,128+code);
        return schedule();
    }
    switch (operation) {
    case Q9A_DEBUG: f->x[0]=(uint64_t)debug_service(a,b);break;
    case Q9A_TIME:
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_BPADDR;
        if (b || !user_range((void *)a,sizeof(struct q9a_time),1)) break;
        *(struct q9a_time *)a=get_wall(); f->x[0]=0;
        break;
    case Q9A_STIME: {
        int status=set_wall(a,b,f->x[2],f->x[3]);
        f->x[0]=(uint64_t)(int64_t)status;
        if (!status) {
            struct q9a_time now=get_wall();
            f->x[1]=now.seconds; f->x[2]=now.usecs;
            if (!a) f->x[3]&=~(uint64_t)Q9A_SETIME_RTC;
        }
        break;
    }
#include "syscalls/io.inc"
    case Q9A_GETSYS: case Q9A_SETSYS: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PARAM;
        uint16_t *value=a==Q9A_SYS_MIN_PRIORITY?&init_config.min_priority:
                        a==Q9A_SYS_MAX_AGE?&init_config.max_age:0;
        if (!value || b!=sizeof(*value)) break;
        if (operation==Q9A_GETSYS) { f->x[0]=*value; break; }
        if (!superuser(current->owner)) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT; break; }
        if (f->x[2]>UINT16_MAX) break;
        *value=(uint16_t)f->x[2];
        if (a==Q9A_SYS_MAX_AGE && *value) for (unsigned int i=0;i<process_capacity;i++) {
            struct process *p=processes[i];
            if(!p) continue;
            if (p->state!=Q9A_READY) continue;
            if (p->priority>*value) p->age=p->priority;
            else if (p->age>*value) p->age=*value;
        }
        order_ready();
        f->x[0]=0; break;
    }
    case Q9A_SSPD: case Q9A_APROC: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PARAM;
        if (b || a>UINT32_MAX) break;
        struct process *target=(operation==Q9A_SSPD && !a)?current:find_process((uint32_t)a);
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_IPRCID;
        if (!target || target->state==Q9A_ZOMBIE || target->debugger || (operation==Q9A_APROC && target==current)) break;
        if (!superuser(current->owner) && current->owner!=target->owner) {
            if (operation==Q9A_APROC) f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT;
            break;
        }
        if (target->state==Q9A_READING || target->io_pending==2) {
            interrupt_reads(target,0);
        } else if (target->state==Q9A_WAITING) {
            target->frame.x[0]=target->frame.x[1]=0;
            target->frame.x[2]=wait_remaining(target); target->waiting=0;
        } else if (target->state==Q9A_SLEEPING) target->frame.x[0]=target->frame.x[1]=0;
        if (operation==Q9A_SSPD) set_state(target,Q9A_SUSPENDED);
        else make_ready(target);
        f->x[0]=0; break;
    }
#include "syscalls/memory.inc"
#include "syscalls/process.inc"
#include "syscalls/modules.inc"
#include "syscalls/signals.inc"
#include "syscalls/reports.inc"
    case Q9A_ALIAS: {
        char name[33],target[256];
        if(!superuser(current->owner)) { f->x[0]=(uint64_t)-(int)Q9_ERR_PERMIT; break; }
        if(!user_string(name,(const char *)a,sizeof name) ||
           (b && !user_string(target,(const char *)b,sizeof target))) {
            f->x[0]=(uint64_t)-225; break;
        }
        struct q9a_io_request request={.service=Q9A_ALIAS,.pid=current->pid,
            .buffer=(uintptr_t)name,.argument=b?(uintptr_t)target:0};
        f->x[0]=(uint64_t)io_service(&request);
        break;
    }
    case Q9A_RDALST: {
        if(!a || b>UINT32_MAX || !user_range((void *)a,b,1)) { f->x[0]=(uint64_t)-225; break; }
        struct q9a_io_request request={.service=Q9A_RDALST,.pid=current->pid,.buffer=a,.count=b};
        f->x[0]=(uint64_t)io_service(&request);
        break;
    }
    case Q9A_DIRECTORIES: {
        if(!b && user_range((void *)a,sizeof(struct q9a_directories),1)) {
            struct q9a_io_request r={.service=Q9A_DIRECTORIES,.pid=current->pid,.buffer=a,.count=sizeof(struct q9a_directories)};
            f->x[0]=(uint64_t)io_service(&r);
        }
        break;
    }
    case Q9A_TICKS: f->x[0] = ticks(); break;
    case Q9A_POWER:
        if(a>=2) {
            if(a>UINT32_MAX) {f->x[0]=(uint64_t)(int64_t)-225;break;}
            if(!superuser(current->owner)) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT;break; }
            if (!io.control) { int error=bind_path_services(); if(error) { f->x[0]=(uint64_t)(int64_t)error; break; } }
            f->x[0]=(uint64_t)(int64_t)io.control(io_state,(uint32_t)a);break;
        }
        q9a_puts(a ? "Rebooting.\r\n" : "Shutting down.\r\n");
        q9a_power(a ? Q9A_POWER_RESET : Q9A_POWER_OFF); break;
    default: break;
    }
    if(retry && current->pid==entered_pid && current->state && current->state==Q9A_RUNNING &&
        (int64_t)f->x[0]!=Q9A_IO_AGAIN && io.ready(io_state,current->pid,current->service_token)>=0) {
        io.cancel(io_state,current->pid);discard_module_file(current);
    }
    if(current->pid==entered_pid && current->state && ((int64_t)f->x[0]==Q9A_IO_AGAIN || (current->state==Q9A_READING && current->io_pending==1)) && io.ready(io_state,current->pid,current->service_token)>=0) {
        current->frame=original;current->frame.pc-=4;
        current->io_request=(struct q9a_io_request){.service=(uint32_t)operation,.pid=current->pid,.token=current->service_token};
        if(operation>=Q9A_I_READ && operation<=Q9A_I_WRITLN) {
            current->io_request.buffer=original.x[1];current->io_request.count=original.x[2];
        } else if(operation==Q9A_LOAD || operation==Q9A_I_OPEN || operation==Q9A_I_CREATE || operation==Q9A_I_CHDIR ||
                  operation==Q9A_I_MAKDIR || operation==Q9A_I_DELETE) {
            current->io_request.buffer=original.x[0];current->io_request.count=1;
        } else if(operation==Q9A_WRITE) {
            current->io_request.buffer=original.x[0];current->io_request.count=original.x[1];
        } else if(operation==Q9A_FORK || operation==Q9A_CHAIN || operation==Q9A_DEBUG) {
            current->io_request.buffer=original.x[0];current->io_request.count=operation==Q9A_DEBUG?sizeof(struct q9a_debug_request):sizeof(struct q9a_fork_request);
        }
        if(operation!=Q9A_READ) current->read_events=0;
        current->io_pending=2;set_state(current,Q9A_READING);
    }
    if(current->pid==entered_pid && current->state==Q9A_RUNNING && current->debugger && current->debug_step) {
        if(current->debug_continue) {
            current->debug_continue=current->debug_skip=current->debug_step=current->debug_syscall=0;
            current->frame.pstate&=~(UINT64_C(1)<<21);
        } else debug_stop(current,Q9DBG_STEPPED,syndrome);
    }
    if(current->pid==entered_pid && current->debugger && current->debug_step &&
       (current->state==Q9A_SLEEPING || current->state==Q9A_WAITING || current->state==Q9A_READING)) current->debug_syscall=1;
    if (current->pid==entered_pid && current->state && current->state!=Q9A_ZOMBIE) deliver_signal(current);
    if (current->pid == entered_pid && current->state) current->system_cycles += counter() - entered_at;
    /* A completed service keeps its remaining time slice. Blocking, explicit
       yield and timer IRQs choose another process; simple console operations
       must not wait behind every CPU-bound job on each byte. */
    if (current->pid == entered_pid && current->state == Q9A_RUNNING) {
        if (!reschedule && may_run(current) && !higher_priority_ready(current)) { resumed_at=counter(); return &current->frame; }
        make_ready(current);
    }
    return schedule();
}
