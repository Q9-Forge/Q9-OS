/* ARM64 execution layer: EL0 processes, timer-preemptive scheduling and Q9 modules. */
#include "abi.h"
#include "boot_info.h"
#include "system.h"
#include "sleep.h"
#include "scheduler.h"
#include "init.h"
#include "rfm.h"
#include "io.h"
#include "module_format.h"
#include "process_data.h"
#include "q9x86_arena.h"
#include "q9x86_moddir.h"
#include "q9x86_errno.h"
#include "q9x86_string.h"

#define MAX_PROCS 16
#define MAX_MODULES 64
struct frame { uint64_t x[31], sp, pc, pstate; };
_Static_assert(sizeof(struct frame) == 272, "context.S frame layout");
#define MAX_SIGNALS 32
#define MAX_INTERCEPT_DEPTH 4
struct intercept_context {
    struct frame frame;
    struct q9a_io_request request;
    uint32_t state, pending, legacy, events;
};
struct user_block { void *address; size_t size; };
struct process {
    struct frame frame;
    uint32_t pid, parent, state, status, waiting, read_events, slice_remaining;
    uint32_t owner;
    uint16_t priority, age;
    uint64_t wake, wait_deadline;
    uint32_t wait_ticks, wait_id, exit_signal;
    uint32_t signals[MAX_SIGNALS], signal_head, signal_count, signal_mask, signal_depth;
    uintptr_t intercept, intercept_data, intercept_return;
    struct intercept_context intercepts[MAX_INTERCEPT_DEPTH];
    struct q9a_io_request io_request;
    uint32_t io_pending, io_legacy;
    unsigned char input_byte;
    void *stack, *data_allocation;
    uint8_t *data;
    uint8_t *image;
    size_t stack_size, data_allocation_size, data_size, image_size;
    struct user_block blocks[Q9A_MAX_MEMORY_BLOCKS];
    uint64_t calls, io_calls, user_cycles, system_cycles, preemptions, created_at, last_service, read_bytes, written_bytes;
    Q9X_ModDirEntry *module;
    uint16_t module_links[MAX_MODULES];
    uintptr_t module_address;
    char module_name[32];
};
extern void q9a_puts(const char *);
extern int q9a_getchar(void);
extern void q9a_power(uint64_t);
extern void q9a_vectors(void);
extern void q9a_enter_user(struct frame *) __attribute__((noreturn));
extern const uint8_t q9a_kernel_module[];
static Q9X_Arena *arena;
static Q9X_ModDir directory;
static Q9X_ModDirEntry modules[MAX_MODULES];
static uint16_t retained_module_links[MAX_MODULES];
static struct process processes[MAX_PROCS], *current;
static uint64_t boot_counter, counter_frequency, resumed_at;
static struct q9a_ticker_ops ticker;
static struct q9a_rtc_ops rtc;
static uint64_t wall_base_us, wall_tick;
static int wall_running;
static unsigned char remote_state[Q9A_RFM_STATE_SIZE] __attribute__((aligned(16)));
static const char *startup[4];
static Q9X_InitConfig init_config;
static unsigned char driver_state[32] __attribute__((aligned(16)));
static struct q9a_io_ops io;
static unsigned char io_state[Q9A_IO_STATE_SIZE] __attribute__((aligned(16)));
static unsigned char scf_state[Q9A_SCF_STATE_SIZE] __attribute__((aligned(16)));
static unsigned char transport_state[Q9A_DWIO_STATE_SIZE] __attribute__((aligned(16)));
static uint64_t clock_ticks, tick_deadline;
void q9a_kernel_fault(void) __attribute__((noreturn));

static uint32_t read32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t counter(void)
{
    uint64_t value;
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(value));
    return value;
}

static void publish_code(uint8_t *image, size_t size)
{
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    size_t line = (size_t)4 << ((ctr >> 16) & 15);
    uintptr_t start = (uintptr_t)image & ~(uintptr_t)(line - 1);
    for (uintptr_t p = start; p < (uintptr_t)image + size; p += line)
        __asm__ volatile("dc cvau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish; ic iallu; dsb ish; isb" : : : "memory");
}

static uint64_t ticks(void)
{
    return clock_ticks;
}

static int inside(uintptr_t p, size_t n, uintptr_t base, size_t size)
{
    return p >= base && p - base <= size && n <= size - (p - base);
}

static int user_range(const void *ptr, size_t n, int write)
{
    uintptr_t p = (uintptr_t)ptr;
    if (inside(p, n, (uintptr_t)current->stack, current->stack_size)) return 1;
    if (inside(p,n,(uintptr_t)current->data,current->data_size)) return 1;
    for (unsigned int i=0;i<Q9A_MAX_MEMORY_BLOCKS;i++)
        if (current->blocks[i].address && inside(p,n,(uintptr_t)current->blocks[i].address,current->blocks[i].size)) return 1;
    if (write) return 0;
    if (inside(p,n,(uintptr_t)current->image,current->image_size)) return 1;
    for (unsigned int i=0;i<MAX_MODULES;i++)
        if (current->module_links[i] && modules[i].module && inside(p,n,(uintptr_t)modules[i].module,modules[i].info.size)) return 1;
    return 0;
}

static int user_string(char *out, const char *in, size_t capacity)
{
    for (size_t i = 0; i < capacity; i++) {
        if (!user_range(in + i, 1, 0)) return 0;
        out[i] = in[i];
        if (!in[i]) return 1;
    }
    return 0;
}

static int superuser(uint32_t owner) { return (owner>>16)==0; }

static struct process *find_process(uint32_t pid)
{
    for (unsigned int i = 0; i < MAX_PROCS; i++)
        if (processes[i].state && processes[i].pid == pid) return &processes[i];
    return 0;
}

static int may_run(const struct process *p)
{ return q9a_sched_eligible(p->priority,p->age,init_config.min_priority); }

/* Ready-queue aging: reset the enqueued task to its priority, age other tasks. */
static void make_ready(struct process *p)
{
    for (unsigned int i=0;i<MAX_PROCS;i++)
        if (&processes[i]!=p && processes[i].state==Q9A_READY)
            processes[i].age=q9a_sched_age(processes[i].priority,processes[i].age,init_config.min_priority,init_config.max_age);
    p->age=p->priority; p->state=Q9A_READY;
}
static int higher_priority_ready(const struct process *p)
{
    for (unsigned int i=0;i<MAX_PROCS;i++)
        if (processes[i].state==Q9A_READY && may_run(&processes[i]) && processes[i].priority>p->priority) return 1;
    return 0;
}

static void free_process_memory(struct process *p)
{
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
    memset(p, 0, sizeof(*p));
}

/* Common system-state I/O service entry. EL0 requests reach this after range
   checks; bootstrap I$Open uses trusted init strings and the same dispatcher. */
static int64_t io_service(const struct q9a_io_request *request)
{ return io.dispatch(io_state, request); }

#include "module_loader.h"

/* Allocate only the new program's memory; process identity and paths stay separate. */
static int prepare_program(struct process *p, Q9X_ModDirEntry *module, const void *parameters,
                           const struct q9a_fork_request *request)
{
    if (!q9a_data_valid(module->module,&module->info)) return -(int)Q9_ERR_NEMOD;
    p->stack_size = module->info.stack_size;
    if (p->stack_size < 4096 || p->stack_size > 65536) return -(int)Q9_ERR_MEMFUL;
    p->stack_size += request->mem_size + request->param_size + sizeof(struct q9a_fork_params) + 33;
    if (Q9X_ArenaAlloc(arena, &p->stack_size, &p->stack) != Q9_ERR_OK) return -(int)Q9_ERR_MEMFUL;
    if (module->info.data_size > 0x100000 || module->info.size > 0x100000) {
        free_process_memory(p); return -(int)Q9_ERR_MEMFUL;
    }
    p->image=(uint8_t *)(uintptr_t)module->module;p->image_size=module->info.size;
    p->data_size=module->info.data_size;
    if (p->data_size) {
        p->data_allocation_size=p->data_size+4095;
        if (Q9X_ArenaAlloc(arena,&p->data_allocation_size,&p->data_allocation)!=Q9_ERR_OK) { free_process_memory(p);return -(int)Q9_ERR_MEMFUL; }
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
    p->frame.pstate = 0x340;
    p->frame.x[0] = (uintptr_t)startup_info;
    p->frame.x[28]=(uintptr_t)p->data;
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
    struct process *p=0;
    for (unsigned int i=0;i<init_config.procs;i++) if (!processes[i].state) { p=&processes[i]; break; }
    if (!p) return -(int)Q9_ERR_PRCFUL;
    memset(p,0,sizeof(*p));
    p->pid=(uint32_t)(p-processes)+1;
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
                q9a_puts("Q9 ARM64: invalid console descriptor or attachment\r\n");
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
    uint32_t error=explicit_path?Q9_ERR_MNF:Q9X_ModDirFind(&directory,name,Q9X_MT_PROGRAM,module);
    if (!error) error=link_module(*module);
    else if (allow_disk) error=load_module_file(name,4,module);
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
    for (unsigned int i = 0; i < MAX_PROCS; i++) {
        struct process *child = &processes[i];
        if (child->state == Q9A_ZOMBIE && child->parent == parent->pid &&
            (!wanted || wanted == child->pid)) return child;
    }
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
    io.exit(io_state, p->pid);
    p->state = Q9A_ZOMBIE;
    p->status = status;
    for (unsigned int i=0;i<MAX_MODULES;i++) while(p->module_links[i]) {
        p->module_links[i]--; (void)unlink_module(&modules[i]);
    }
    (void)unlink_module(p->module);
    free_process_memory(p);
    /* Surviving children become parentless; dead children need no waiter. */
    for (unsigned int i = 0; i < MAX_PROCS; i++) {
        struct process *child = &processes[i];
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
        parent->frame.x[0] = (uint64_t)(int64_t)Q9A_READ_CHILD;
        parent->read_events = 0; parent->io_pending = 0; make_ready(parent);
    }
    if (exit_signal) (void)queue_signal(parent,exit_signal);
}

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
    if (p->signal_mask || !p->signal_count || p->signal_depth == MAX_INTERCEPT_DEPTH) return;
    uint32_t code=p->signals[p->signal_head];
    if (!p->intercept || !inside(p->frame.sp, 0, (uintptr_t)p->stack+512, p->stack_size-512) || (p->frame.sp & 15)) {
        end_process(p,code); return;
    }
    struct intercept_context *saved=&p->intercepts[p->signal_depth++];
    *saved=(struct intercept_context){.frame=p->frame,.request=p->io_request,.state=p->state,
        .pending=p->io_pending,.legacy=p->io_legacy,.events=p->read_events};
    p->signal_head=(p->signal_head+1)%MAX_SIGNALS; p->signal_count--; p->signal_mask++;
    p->frame.pc=p->intercept; p->frame.x[0]=code; p->frame.x[1]=p->signal_count;
    p->frame.x[28]=p->intercept_data; p->frame.x[30]=p->intercept_return;
    p->io_pending=p->read_events=0;
    if (p->state!=Q9A_RUNNING) make_ready(p);
}
static void interrupt_reads(struct process *p, uint32_t code)
{
    io.cancel(io_state,p->pid);
    if (p->state==Q9A_READING) {
        p->frame.x[0]=(uint64_t)(int64_t)(p->io_legacy ? -1 : -233);
        p->frame.x[1]=code; p->io_pending=p->read_events=0; make_ready(p);
    }
    for (uint32_t i=0;i<p->signal_depth;i++) {
        struct intercept_context *saved=&p->intercepts[i];
        if (saved->state==Q9A_READING) {
            saved->frame.x[0]=(uint64_t)(int64_t)(saved->legacy ? -1 : -233);
            saved->frame.x[1]=code; saved->pending=saved->events=0; saved->state=Q9A_RUNNING;
        }
    }
}
static void cancel_block_reads(struct process *p, const struct user_block *block)
{
    int cancelled=0;
    for (unsigned int i=0;i<p->signal_depth;i++) {
        struct intercept_context *saved=&p->intercepts[i];
        if (!saved->pending || !saved->request.count ||
            !inside(saved->request.buffer,(size_t)saved->request.count,(uintptr_t)block->address,block->size)) continue;
        if (!cancelled) { io.cancel(io_state,p->pid); cancelled=1; }
        saved->frame.x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_BPADDR;
        saved->frame.x[1]=0; saved->pending=saved->events=0; saved->state=Q9A_RUNNING;
    }
}

static int queue_signal(struct process *p, uint32_t code)
{
    if (code==Q9A_S_KILL) { end_process(p,code); return 0; }
    if (code==Q9A_S_WAKE) {
        if (p->state==Q9A_SLEEPING) {
            p->frame.x[0]=0; p->frame.x[1]=code; make_ready(p);
        } else if (p->state==Q9A_SUSPENDED) make_ready(p);
        return 0;
    }
    uint32_t capacity=init_config.max_signals;
    if (p->signal_count>=capacity || (code>=32 && p->signal_count==capacity-1 && !pending_deadly(p))) return -233;
    p->signals[(p->signal_head+p->signal_count++)%MAX_SIGNALS]=code;
    if (code<32) interrupt_reads(p,code);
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
static void update_waiters(void)
{
    uint64_t now = ticks();
    for (unsigned int i = 0; i < MAX_PROCS; i++) {
        struct process *p = &processes[i];
        if (p->state == Q9A_SLEEPING && now >= p->wake) {
            p->frame.x[0] = 0; make_ready(p);
        }
        if (p->state == Q9A_WAITING && now >= p->wait_deadline) {
            p->frame.x[0]=(uint64_t)(int64_t)-0x70001; p->frame.x[1]=p->frame.x[2]=0;
            make_ready(p);
        }
        if (p->state == Q9A_READING) {
            int64_t n = io_service(&p->io_request);
            if (n != Q9A_IO_AGAIN) {
                uint32_t signal=keyboard_signal(n);
                if (signal) n=-233;
                p->frame.x[0] = (uint64_t)(p->io_legacy ? n > 0 ? p->input_byte : -1 : n);
                if (signal) p->frame.x[1]=signal;
                if (n > 0) p->read_bytes += (uint64_t)n;
                p->io_pending = 0; p->read_events = 0; make_ready(p);
                if (signal) (void)queue_signal(p,signal);
            }
        }
    }
}

static struct frame *schedule(void)
{
    unsigned int after = current ? (unsigned int)(current - processes) : MAX_PROCS - 1;
    for (;;) {
        update_waiters();
        struct process *chosen=0;
        for (unsigned int offset=1;offset<=MAX_PROCS;offset++) {
            struct process *p=&processes[(after+offset)%MAX_PROCS];
            if (p->state==Q9A_READY && may_run(p) && (!chosen || p->age>chosen->age)) chosen=p;
        }
        if (chosen) {
            deliver_signal(chosen);
            if (chosen->state!=Q9A_READY) continue;
            chosen->state=Q9A_RUNNING; chosen->slice_remaining=init_config.slice;
            current=chosen; resumed_at=counter(); return &chosen->frame;
        }
        /* EL1 is otherwise non-preemptible. Idle unmasks IRQ only while
           waiting; the EL1 IRQ path updates the clock and returns here. */
        __asm__ volatile("msr daifclr, #2; wfi; msr daifset, #2" : : : "memory");
    }
}

struct frame *q9a_interrupt(struct frame *frame)
{
    uint64_t entered_at = counter();
    uint32_t token = ticker.acknowledge();
    uint32_t id = token & 1023;
    if (id >= 1020) return frame; /* spurious IRQ: nothing to acknowledge */
    if (id != ticker.interrupt_id) {
        ticker.complete(token); q9a_kernel_fault();
    }
    uint64_t elapsed = 0;
    if (entered_at >= tick_deadline) {
        elapsed = (entered_at - tick_deadline) / ticker.period + 1;
        clock_ticks += elapsed;
        tick_deadline += elapsed * ticker.period;
    }
    ticker.arm(tick_deadline); /* remove the level before end-of-interrupt */
    ticker.complete(token);
    if ((frame->pstate & 15) != 0) return frame; /* resume interrupted EL1 idle */
    current->user_cycles += entered_at - resumed_at;
    update_waiters();
    if (elapsed < current->slice_remaining && may_run(current) && !higher_priority_ready(current)) {
        current->slice_remaining -= (uint32_t)elapsed;
        current->system_cycles += counter() - entered_at;
        resumed_at = counter();
        return frame;
    }
    current->preemptions++;
    current->frame = *frame;
    make_ready(current);
    current->system_cycles += counter() - entered_at;
    return schedule();
}

static int ticker_function(uintptr_t address, const Q9X_ModDirEntry *module)
{
    return !(address & 3) && inside(address, 4, (uintptr_t)module->module + 88, module->info.size - 92);
}

static Q9X_ModDirEntry *require_io_module(const char *name, unsigned int type)
{
    Q9X_ModDirEntry *m;
    if (Q9X_ModDirFind(&directory, name, (uint16_t)type, &m) != Q9_ERR_OK || !m->info.exec_offset) {
        q9a_puts("Q9 ARM64: required I/O module missing: "); q9a_puts(name); q9a_puts("\r\n"); q9a_kernel_fault();
    }
    publish_code((uint8_t *)(uintptr_t)m->module, m->info.size);
    if (Q9X_ModDirLinkEntry(&directory, m) != Q9_ERR_OK) q9a_kernel_fault();
    return m;
}
static int link_io_module(void *context, const char *name, unsigned int type, struct q9a_module_view *view)
{
    (void)context;
    Q9X_ModDirEntry *m;
    if (Q9X_ModDirFind(&directory, name, (uint16_t)type, &m) != Q9_ERR_OK) {
        q9a_puts("Q9 ARM64: required I/O module missing: "); q9a_puts(name); q9a_puts("\r\n"); return -221;
    }
    if (type != Q9X_MT_DESCRIPTOR) publish_code((uint8_t *)(uintptr_t)m->module, m->info.size);
    if (Q9X_ModDirLinkEntry(&directory, m) != Q9_ERR_OK) return -221;
    *view = (struct q9a_module_view){m->module, m->info.size, m->info.exec_offset, m->info.name_offset};
    return 0;
}
static void unlink_io_module(void *context, const struct q9a_module_view *view)
{
    (void)context;
    for (unsigned int i = 0; i < MAX_MODULES; i++) if (modules[i].module == view->image) {
        Q9X_ModDirUnlink(&directory, &modules[i]); return;
    }
}
static void start_ioman(void)
{
    struct q9a_io_dependencies deps = {.link_module = link_io_module,
        .unlink_module = unlink_io_module, .driver_state = driver_state, .driver_size = sizeof(driver_state),
        .console_state = scf_state, .remote_state = remote_state, .remote_size = sizeof(remote_state),
        .transport_state = transport_state, .transport_size = sizeof(transport_state), .path_limit = init_config.paths};
    Q9X_ModDirEntry *m = require_io_module(init_config.ioman, Q9X_MT_SYSTEM);
    q9a_io_init init = (q9a_io_init)(uintptr_t)(m->module + m->info.exec_offset);
    if (init(io_state, sizeof(io_state), &deps, &io) || io.abi != Q9A_IO_ABI ||
        !ticker_function((uintptr_t)io.fork, m) || !ticker_function((uintptr_t)io.exit, m) ||
        !ticker_function((uintptr_t)io.cancel, m) || !ticker_function((uintptr_t)io.dispatch, m)) {
        q9a_puts("Q9 ARM64: invalid console descriptor or attachment\r\n"); q9a_kernel_fault();
    }
}

static void start_ticker(void)
{
    Q9X_ModDirEntry *module;
    if (Q9X_ModDirFind(&directory, init_config.ticker, Q9X_MT_SYSTEM, &module) != Q9_ERR_OK) {
        q9a_puts("Q9 ARM64: required ticker "); q9a_puts(init_config.ticker); q9a_puts(" not found\r\n"); q9a_kernel_fault();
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
static int attach_rtc(void)
{
    if (rtc.abi==Q9A_RTC_ABI) return 0;
    if (!init_config.rtclock[0]) return -(int)Q9_ERR_NOCLK;
    Q9X_ModDirEntry *module;
    if (Q9X_ModDirFind(&directory,init_config.rtclock,Q9X_MT_SYSTEM,&module)!=Q9_ERR_OK) return -(int)Q9_ERR_MNF;
    if (!module->info.exec_offset) return -(int)Q9_ERR_NEMOD;
    publish_code((uint8_t *)(uintptr_t)module->module,module->info.size);
    q9a_rtc_init init=(q9a_rtc_init)(uintptr_t)(module->module+module->info.exec_offset);
    if (init(&rtc) || rtc.abi!=Q9A_RTC_ABI ||
        !ticker_function((uintptr_t)rtc.read,module) || !ticker_function((uintptr_t)rtc.write,module)) {
        memset(&rtc,0,sizeof(rtc)); return -(int)Q9_ERR_NEMOD;
    }
    if (Q9X_ModDirLinkEntry(&directory,module)!=Q9_ERR_OK) { memset(&rtc,0,sizeof(rtc)); return -(int)Q9_ERR_MNF; }
    return 0;
}
static int set_wall(uint64_t seconds, uint64_t edition, uint64_t usecs, uint64_t flags)
{
    if (seconds>UINT32_MAX || (edition!=1 && edition!=2) ||
        (edition==2 && seconds && (usecs>=1000000 || flags&~(uint64_t)Q9A_SETIME_RTC))) return -(int)Q9_ERR_PARAM;
    int hardware=!seconds || edition==1 || (flags&Q9A_SETIME_RTC);
    if (hardware) {
        int error=attach_rtc();
        if (error && (!seconds || error!=-(int)Q9_ERR_NOCLK)) return error;
    }
    if (!seconds) { seconds=rtc.read(); usecs=0; }
    else {
        if (hardware && rtc.abi==Q9A_RTC_ABI) rtc.write((uint32_t)seconds);
        if (edition==1) usecs=0;
    }
    wall_base_us=seconds*UINT64_C(1000000)+(usecs/10000)*10000;
    wall_tick=ticks(); wall_running=1;
    return 0;
}
static struct q9a_time get_wall(void)
{
    if (!wall_running) return (struct q9a_time){0,0,0};
    uint64_t usecs=wall_base_us+(ticks()-wall_tick)*10000;
    uint32_t fraction=(uint32_t)(usecs%1000000);
    return (struct q9a_time){(uint32_t)(usecs/1000000),100U<<16|fraction/10000,fraction};
}

void q9a_kernel_fault(void)
{
    uint64_t syndrome, address, pc;
    __asm__ volatile("mrs %0, esr_el1" : "=r"(syndrome));
    __asm__ volatile("mrs %0, far_el1" : "=r"(address));
    __asm__ volatile("mrs %0, elr_el1" : "=r"(pc));
    q9a_puts("Q9 ARM64: kernel exception ESR/FAR/PC ");
    uint64_t values[3] = {syndrome, address, pc};
    for (unsigned int i = 0; i < 3; i++) {
        char text[18];
        for (unsigned int j = 0; j < 16; j++) text[j] = "0123456789abcdef"[(values[i] >> (60 - j * 4)) & 15];
        text[16] = ' '; text[17] = 0; q9a_puts(text);
    }
    q9a_puts("\r\n");
    for (;;) __asm__ volatile("wfe");
}

struct frame *q9a_exception(struct frame *frame, uint64_t syndrome)
{
    uint64_t entered_at = counter();
    uint32_t entered_pid = current->pid;
    current->user_cycles += entered_at - resumed_at;
    if ((syndrome >> 26) == 0x15) {
        current->calls++; current->last_service = frame->x[8];
        if (frame->x[8] == Q9A_READ || frame->x[8] == Q9A_WRITE || (frame->x[8] >= Q9A_I_DUP && frame->x[8] <= Q9A_I_CLOSE)) current->io_calls++;
    }
    current->frame = *frame;
    current->state = Q9A_RUNNING;
    struct frame *f = &current->frame;
    uint64_t operation = f->x[8], a = f->x[0], b = f->x[1];
    int reschedule = operation == Q9A_YIELD;
    f->x[0] = (uint64_t)-1;
    if ((syndrome >> 26) != 0x15) {
        q9a_puts("Q9 ARM64: process fault; child terminated\r\n");
        end_process(current, 128 + (uint32_t)(syndrome >> 26));
        return schedule();
    }
    switch (operation) {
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
    case Q9A_I_DELETE: case Q9A_I_MAKDIR: case Q9A_I_CREATE: case Q9A_I_CHDIR: case Q9A_I_OPEN: case Q9A_I_DUP: case Q9A_I_CLOSE:
    case Q9A_I_READ: case Q9A_I_WRITE: case Q9A_I_READLN: case Q9A_I_WRITLN:
    case Q9A_I_SEEK: case Q9A_I_GETSTT: case Q9A_I_SETSTT: {
        struct q9a_io_request r = {.service = (uint32_t)operation, .pid = current->pid, .path = a};
        char name[256];
        if (operation == Q9A_I_DELETE || operation == Q9A_I_MAKDIR || operation == Q9A_I_CREATE || operation == Q9A_I_OPEN || operation == Q9A_I_CHDIR) {
            if (!user_string(name, (const char *)a, sizeof(name))) { f->x[0] = (uint64_t)-225; break; }
            r.buffer = (uintptr_t)name; r.argument = b;
            if (operation==Q9A_I_CREATE || operation==Q9A_I_MAKDIR) {
                if (f->x[2]>UINT32_MAX || f->x[3]>UINT32_MAX) { f->x[0]=(uint64_t)-225; break; }
                r.count=f->x[2]; r.path=f->x[3];
            }
        } else if (operation >= Q9A_I_READ && operation <= Q9A_I_WRITLN) {
            r.buffer = b; r.count = f->x[2];
            if (r.count > 4096 || !user_range((void *)b, (size_t)r.count, operation == Q9A_I_READ || operation == Q9A_I_READLN)) {
                f->x[0] = (uint64_t)-225; break;
            }
        } else {
            r.argument = b;
            if (operation==Q9A_I_SETSTT && (b==Q9A_SS_SIZE || b==Q9A_SS_ATTR)) {
                if (f->x[2]>UINT32_MAX) { f->x[0]=(uint64_t)-225; break; }
                r.count=f->x[2];
            }
            if ((operation == Q9A_I_GETSTT || operation == Q9A_I_SETSTT) && b == Q9A_SS_PATHOPT) {
                r.buffer = f->x[2]; r.count = f->x[3];
                if (r.count != sizeof(struct q9a_scf_path_options) ||
                    !user_range((void *)(uintptr_t)r.buffer, (size_t)r.count, operation == Q9A_I_GETSTT)) {
                    f->x[0] = (uint64_t)-225; break;
                }
            }
        }
        if (operation==Q9A_I_GETSTT && b==Q9A_SS_FD) {
            r.buffer=f->x[2]; r.count=f->x[3];
            if (r.count>256 || !user_range((void *)(uintptr_t)r.buffer,(size_t)r.count,1)) { f->x[0]=(uint64_t)-225; break; }
        }
        if (operation == Q9A_I_GETSTT && b == Q9A_SS_FDINFO) {
            r.buffer = f->x[2]; r.count = f->x[3];
            if (r.count != sizeof(struct q9a_fd_info) ||
                !user_range((void *)(uintptr_t)r.buffer, (size_t)r.count, 1)) {
                f->x[0] = (uint64_t)-225; break;
            }
        }
        if (operation==Q9A_I_READ || operation==Q9A_I_READLN) {
            if (pending_deadly(current)) { f->x[0]=(uint64_t)(int64_t)-233; f->x[1]=pending_deadly(current); break; }
            if (suspended_read(current)) { f->x[0]=(uint64_t)(int64_t)-250; break; }
        }
        int64_t n = io_service(&r);
        if (n == Q9A_IO_AGAIN && (operation == Q9A_I_READ || operation == Q9A_I_READLN)) {
            current->io_request = r; current->io_pending = 1; current->io_legacy = 0; current->read_events = 0;
            current->state = Q9A_READING;
        } else {
            uint32_t signal=keyboard_signal(n);
            f->x[0] = (uint64_t)(signal ? -233 : n);
            if (signal) { f->x[1]=signal; (void)queue_signal(current,signal); }
            if (n > 0 && (operation == Q9A_I_READ || operation == Q9A_I_READLN)) current->read_bytes += (uint64_t)n;
            if (n > 0 && (operation == Q9A_I_WRITE || operation == Q9A_I_WRITLN)) current->written_bytes += (uint64_t)n;
        }
        break;
    }
    case Q9A_WRITE:
        if (b <= 4096 && user_range((const void *)a, (size_t)b, 0)) {
            struct q9a_io_request r = {.service = Q9A_I_WRITE, .pid = current->pid, .path = 1, .buffer = a, .count = b};
            int64_t n = io_service(&r);
            if (n >= 0) current->written_bytes += (uint64_t)n;
            f->x[0] = (uint64_t)(n < 0 ? -1 : n);
        }
        break;
    case Q9A_READ: {
        if (a > Q9A_READ_NOTIFY_CHILD || suspended_read(current)) break;
        if (pending_deadly(current)) { f->x[1]=pending_deadly(current); break; }
        if (a == Q9A_READ_NOTIFY_CHILD && finished_child(current, 0)) {
            f->x[0] = (uint64_t)(int64_t)Q9A_READ_CHILD; break;
        }
        struct q9a_io_request r = {.service = Q9A_I_READ, .pid = current->pid, .path = 0,
            .buffer = (uintptr_t)&current->input_byte, .count = 1};
        int64_t n = io_service(&r);
        if (n == Q9A_IO_AGAIN) {
            current->io_request = r; current->io_pending = 1; current->io_legacy = 1;
            current->read_events = (uint32_t)a; current->state = Q9A_READING;
        } else {
            if (n > 0) { current->read_bytes++; f->x[0] = current->input_byte; }
            uint32_t signal=keyboard_signal(n);
            if (signal) { f->x[1]=signal; (void)queue_signal(current,signal); }
        }
        break;
    }
    case Q9A_GETSYS: case Q9A_SETSYS: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PARAM;
        uint16_t *value=a==Q9A_SYS_MIN_PRIORITY?&init_config.min_priority:
                        a==Q9A_SYS_MAX_AGE?&init_config.max_age:0;
        if (!value || b!=sizeof(*value)) break;
        if (operation==Q9A_GETSYS) { f->x[0]=*value; break; }
        if (!superuser(current->owner)) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT; break; }
        if (f->x[2]>UINT16_MAX) break;
        *value=(uint16_t)f->x[2];
        if (a==Q9A_SYS_MAX_AGE && *value) for (unsigned int i=0;i<MAX_PROCS;i++) {
            struct process *p=&processes[i];
            if (p->state!=Q9A_READY) continue;
            if (p->priority>*value) p->age=p->priority;
            else if (p->age>*value) p->age=*value;
        }
        f->x[0]=0; break;
    }
    case Q9A_SSPD: case Q9A_APROC: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PARAM;
        if (b || a>UINT32_MAX) break;
        struct process *target=(operation==Q9A_SSPD && !a)?current:find_process((uint32_t)a);
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_IPRCID;
        if (!target || target->state==Q9A_ZOMBIE || (operation==Q9A_APROC && target==current)) break;
        if (!superuser(current->owner) && current->owner!=target->owner) {
            if (operation==Q9A_APROC) f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT;
            break;
        }
        if (target->state==Q9A_READING) {
            io.cancel(io_state,target->pid);
            target->frame.x[0]=(uint64_t)(int64_t)(target->io_legacy?-1:-233);
            target->frame.x[1]=0; target->io_pending=target->read_events=0;
        } else if (target->state==Q9A_WAITING) {
            target->frame.x[0]=target->frame.x[1]=0;
            target->frame.x[2]=wait_remaining(target); target->waiting=0;
        } else if (target->state==Q9A_SLEEPING) target->frame.x[0]=target->frame.x[1]=0;
        if (operation==Q9A_SSPD) target->state=Q9A_SUSPENDED;
        else make_ready(target);
        f->x[0]=0; break;
    }
    case Q9A_SRQMEM: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PARAM; f->x[1]=0;
        if (!a || a>UINT32_MAX || b>UINT16_MAX) break;
        if (b) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_NORAM; break; }
        struct user_block *slot=0;
        for (unsigned int i=0;i<Q9A_MAX_MEMORY_BLOCKS;i++)
            if (!current->blocks[i].address) { slot=&current->blocks[i]; break; }
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MEMFUL;
        if (!slot) break;
        size_t size=a==UINT32_MAX?Q9X_ArenaLargestFree(arena):(size_t)a;
        if (!size) break;
        void *address=0;
        uint32_t error=Q9X_ArenaAlloc(arena,&size,&address);
        if (error) { f->x[0]=(uint64_t)(int64_t)-(int)error; break; }
        memset(address,0,size);
        *slot=(struct user_block){address,size};
        f->x[0]=(uintptr_t)address; f->x[1]=size; break;
    }
    case Q9A_SRTMEM: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_BPADDR;
        if (b>UINT32_MAX) break;
        if (!b) { f->x[0]=0; break; }
        size_t size=((size_t)b+Q9X_ARENA_GRANULE-1)&~(size_t)(Q9X_ARENA_GRANULE-1);
        for (unsigned int i=0;i<Q9A_MAX_MEMORY_BLOCKS;i++) {
            struct user_block *block=&current->blocks[i];
            if ((uintptr_t)block->address!=a || block->size!=size) continue;
            uint32_t error=Q9X_ArenaFree(arena,block->address,block->size);
            if (!error) { cancel_block_reads(current,block); *block=(struct user_block){0}; }
            f->x[0]=(uint64_t)(int64_t)-(int)error; break;
        }
        break;
    }
    case Q9A_ID: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_BPADDR;
        if (b || !user_range((void *)a,sizeof(struct q9a_identity),1)) break;
        struct q9a_identity identity={.pid=current->pid,.priority=current->priority,
            .age=current->age,.schedule=0,.owner=current->owner};
        memcpy((void *)a,&identity,sizeof(identity)); f->x[0]=0; break;
    }
    case Q9A_SPRIOR: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_IPRCID;
        struct process *target=a<=UINT32_MAX?find_process((uint32_t)a):0;
        if (!target || target->state==Q9A_ZOMBIE ||
            (!superuser(current->owner) && current->owner!=target->owner)) break;
        if (b>UINT16_MAX) { f->x[0]=(uint64_t)-225; break; }
        target->priority=target->age=(uint16_t)b; f->x[0]=0; break;
    }
    case Q9A_SUSER: {
        f->x[0]=(uint64_t)-225;
        if (b || a>UINT32_MAX) break;
        uint32_t module_owner=read32(current->module->module+8);
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT;
        if (superuser(current->owner) || superuser(module_owner) || a==module_owner) {
            current->owner=(uint32_t)a; f->x[0]=0;
        }
        break;
    }
    case Q9A_CHAIN: case Q9A_FORK: {
        struct q9a_fork_request request;
        char name[256]; unsigned char parameters[Q9A_MAX_PARAMS];
        f->x[0]=(uint64_t)-225;
        if (b || !user_range((const void *)a,sizeof(request),0)) {
            if (operation==Q9A_CHAIN) end_process(current,Q9_ERR_PARAM);
            break;
        }
        memcpy(&request,(const void *)a,sizeof(request));
        if (request.param_size>Q9A_MAX_PARAMS || request.mem_size>Q9A_MAX_EXTRA_MEMORY ||
            request.path_count>32 || request.orphan ||
            ((request.type_lang>>8) && (request.type_lang>>8)!=Q9X_MT_PROGRAM) ||
            ((request.type_lang&255) && (request.type_lang&255)!=1) ||
            !user_string(name,(const char *)(uintptr_t)request.mod_name,sizeof(name)) ||
            (request.param_size && !user_range((const void *)(uintptr_t)request.params,request.param_size,0))) {
            if (operation==Q9A_CHAIN) end_process(current,Q9_ERR_PARAM);
            break;
        }
        if (request.param_size) memcpy(parameters,(const void *)(uintptr_t)request.params,request.param_size);
        if (operation==Q9A_FORK) f->x[0]=(uint64_t)(int64_t)spawn(name,parameters,&request,current->pid);
        else {
            /* Chain never returns: errors are reported to the parent as exit status. */
            io.cancel(io_state,current->pid);
            for (unsigned int i=request.path_count;i<32;i++) {
                struct q9a_io_request close={.service=Q9A_I_CLOSE,.pid=current->pid,.path=i};
                (void)io_service(&close);
            }
            (void)unlink_module(current->module); current->module=0;
            free_process_memory(current);
            Q9X_ModDirEntry *module=0;
            uint32_t error=find_program(name,1,&module);
            if (error) { end_process(current,error); break; }
            set_primary(current,module);
            if (request.priority) current->priority=request.priority;
            int prepared=prepare_program(current,module,parameters,&request);
            if (prepared) { end_process(current,(uint32_t)-prepared); break; }
            current->signal_head=current->signal_count=current->signal_mask=current->signal_depth=0;
            current->intercept=current->intercept_data=current->intercept_return=0;
            memset(current->intercepts,0,sizeof(current->intercepts));
            current->io_pending=current->io_legacy=current->read_events=0;
            memset(&current->io_request,0,sizeof(current->io_request));
            current->age=current->priority;
        }
        break;
    }
    case Q9A_LINK: case Q9A_LOAD: {
        char name[256]; Q9X_ModDirEntry *module=0;
        f->x[0]=(uint64_t)(int64_t)-225;
        uint64_t selector=operation==Q9A_LINK ? b&~(uint64_t)Q9A_LINK_KEEP : b;
        if (selector>UINT16_MAX || !user_string(name,(const char *)a,sizeof(name)) || !name[0]) break;
        int retain=(operation==Q9A_LOAD && (b&Q9A_LOAD_KEEP)) || (operation==Q9A_LINK && (b&Q9A_LINK_KEEP));
        if(retain && !superuser(current->owner)) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT; break; }
        uint32_t error;
        if (operation==Q9A_LOAD) {
            error=load_module_file(name,(uint32_t)b&~Q9A_LOAD_KEEP,&module);
        }
        else {
            error=Q9X_ModDirFind(&directory,name,(uint16_t)(selector>>8),&module);
            if(!error && (selector&255) && (selector&255)!=module->info.language) error=Q9_ERR_MNF;
            if(!error) error=link_module(module);
        }
        if(error) { f->x[0]=(uint64_t)(int64_t)-(int)error; break; }
        if(retain) retained_module_links[module-modules]++;
        else current->module_links[module-modules]++;
        f->x[0]=(uintptr_t)module->module; f->x[1]=module->info.exec_offset?(uintptr_t)module->module+module->info.exec_offset:0;
        break;
    }
    case Q9A_UNLINK: case Q9A_UNLOAD: {
        f->x[0]=(uint64_t)(int64_t)-221;
        Q9X_ModDirEntry *module=0;
        if(operation==Q9A_UNLINK) module=Q9X_ModDirAt(&directory,(const uint8_t *)a);
        else {
            char name[256];
            if(!user_string(name,(const char *)a,sizeof(name))) { f->x[0]=(uint64_t)(int64_t)-225; break; }
            (void)Q9X_ModDirFind(&directory,name,0,&module);
        }
        if(b || !module) break;
        if(current->module_links[module-modules]) current->module_links[module-modules]--;
        else if(operation==Q9A_UNLOAD && superuser(current->owner) && retained_module_links[module-modules]) retained_module_links[module-modules]--;
        else {
            if(operation==Q9A_UNLOAD) {
                if(module->link_count || module->group || module->info.type!=Q9X_MT_PROGRAM)
                    f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MODBSY;
                else if(!superuser(current->owner)) f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT;
                else { retire_boot_program(module); f->x[0]=0; }
            }
            break;
        }
        int was_boot_program=!module->group && module->info.type==Q9X_MT_PROGRAM;
        uint32_t error=unlink_module(module);
        if(!error && operation==Q9A_UNLOAD && was_boot_program && !module->link_count)
            retire_boot_program(module);
        f->x[0]=(uint64_t)(int64_t)-(int)error;
        break;
    }
    case Q9A_ICPT:
        f->x[0]=(uint64_t)(int64_t)-225;
        if (!a || (signal_code_address(current,a) && signal_code_address(current,f->x[2]) &&
            (!b || b==(uintptr_t)current->data))) {
            current->intercept=a; current->intercept_data=b?b:(uintptr_t)current->data;
            current->intercept_return=f->x[2]; f->x[0]=0;
        }
        break;
    case Q9A_SIGMASK:
        f->x[0]=(uint64_t)(int64_t)-225;
        if (!a) { current->signal_mask=0; f->x[0]=0; }
        else if (a==1 && current->signal_mask<UINT32_MAX) { current->signal_mask++; f->x[0]=0; }
        else if (a==UINT64_MAX || a==UINT32_MAX) {
            if (current->signal_mask) current->signal_mask--;
            f->x[0]=0;
        }
        break;
    case Q9A_RTE:
        f->x[0]=(uint64_t)(int64_t)-225;
        if (!a && current->signal_depth) {
            struct intercept_context *saved=&current->intercepts[--current->signal_depth];
            current->frame=saved->frame; current->state=saved->state;
            if (current->state==Q9A_READY) current->state=Q9A_RUNNING;
            current->io_request=saved->request; current->io_pending=saved->pending;
            current->io_legacy=saved->legacy; current->read_events=saved->events;
            if (current->signal_mask) current->signal_mask--;
            if (current->state==Q9A_READING && current->read_events==Q9A_READ_NOTIFY_CHILD && finished_child(current,0)) {
                io.cancel(io_state,current->pid);
                current->frame.x[0]=(uint64_t)(int64_t)Q9A_READ_CHILD;
                current->io_pending=current->read_events=0; current->state=Q9A_RUNNING;
            }
        }
        break;
    case Q9A_WAITID:
        f->x[0]=(uint64_t)(int64_t)-225;
        if (!a || a>UINT32_MAX || b>UINT32_MAX || f->x[2]>Q9A_WT_RELEASE) break;
        {
            struct process *child=find_process((uint32_t)a);
            if (!child || child->parent!=current->pid) { f->x[0]=(uint64_t)(int64_t)-224; break; }
            if (f->x[2]) {
                if (f->x[2]==Q9A_WT_RELEASE) { child->exit_signal=0; f->x[0]=0; }
                else if (!b) break;
                else if (child->state==Q9A_ZOMBIE) f->x[0]=(uint64_t)(int64_t)queue_signal(current,(uint32_t)b);
                else { child->exit_signal=(uint32_t)b; f->x[0]=0; }
                break;
            }
            b=f->x[3];
        }
        /* Native blocking WaitID shares Wait's result registers and timeout rules. */
        __attribute__((fallthrough));
    case Q9A_WAIT: {
        f->x[0]=(uint64_t)(int64_t)-225;
        if (a>UINT32_MAX || b>UINT32_MAX) break;
        current->signal_mask=0; current->wait_ticks=(uint32_t)b;
        current->wait_id=operation==Q9A_WAITID;
        uint64_t duration=b & 0x7fffffffU;
        if (b & 0x80000000U) { duration=duration*100/256; if (!duration && (b & 0x7fffffffU)) duration=1; }
        current->wait_deadline=(!b || (b==0x80000000U)) ? UINT64_MAX : ticks()+duration;
        f->x[1]=f->x[2]=0;
        int children=0;
        for (unsigned int i=0;i<MAX_PROCS;i++)
            if (processes[i].state && processes[i].parent==current->pid && (!a || processes[i].pid==a)) children++;
        f->x[0]=(uint64_t)(int64_t)-226;
        if (!children) break;
        if (current->signal_count) {
            f->x[0]=(uint64_t)(int64_t)(current->wait_id ? -233 : 0);
            if (current->wait_id) f->x[1]=current->signals[current->signal_head];
            f->x[2]=wait_remaining(current); break;
        }
        if (!collect(current,(uint32_t)a)) {
            f->x[0]=0;
            if (b!=Q9A_WAIT_NOHANG) { current->waiting=(uint32_t)a; current->state=Q9A_WAITING; }
        }
        break;
    }
    case Q9A_EXIT: end_process(current, (uint32_t)a); break;
    case Q9A_SLEEP:
        if (a <= UINT32_MAX) {
            current->signal_mask=0;
            uint64_t delay=q9a_sleep_delay((uint32_t)a,100);
            f->x[0]=f->x[1]=0;
            if (current->signal_count) f->x[1]=current->signals[current->signal_head];
            else if (!delay) reschedule=1;
            else { current->wake=delay==UINT64_MAX ? UINT64_MAX : ticks()+delay; current->state=Q9A_SLEEPING; }
        }
        break;
    case Q9A_YIELD: f->x[0]=0; break;
    case Q9A_SEND: {
        f->x[0]=(uint64_t)(int64_t)-225;
        if (a>UINT32_MAX || !b || b>UINT32_MAX) break;
        struct process *target=a ? find_process((uint32_t)a) : 0;
        if (a) {
            f->x[0]=(uint64_t)(int64_t)-224;
            if (target && target->state!=Q9A_ZOMBIE) {
                int result=send_signal(target,(uint32_t)b);
                if (current->pid==entered_pid && current->state==Q9A_RUNNING) f->x[0]=(uint64_t)(int64_t)result;
            }
        } else {
            int result=0;
            for (unsigned int i=0;i<MAX_PROCS;i++) {
                struct process *p=&processes[i];
                if (p==current || !p->state || p->state==Q9A_ZOMBIE || p->owner!=current->owner) continue;
                int error=send_signal(p,(uint32_t)b); if(error) result=error;
            }
            f->x[0]=(uint64_t)(int64_t)result;
        }
        break;
    }
    case Q9A_MEMORY:
        if (user_range((void *)a, sizeof(struct q9a_memory), 1)) {
            struct q9a_memory info = {arena->total_size, arena->free_size, Q9X_ArenaLargestFree(arena)};
            memcpy((void *)a, &info, sizeof(info)); f->x[0] = 0;
        }
        break;
    case Q9A_MEMMAP: {
        Q9X_ArenaBlock *block = arena->free_list;
        for (uint64_t i = 0; i < a && block; i++) block = block->next;
        if (block && user_range((void *)b, sizeof(struct q9a_segment), 1)) {
            struct q9a_segment segment = {(uintptr_t)block, block->size};
            memcpy((void *)b, &segment, sizeof(segment)); f->x[0] = 0;
        }
        break;
    }
    case Q9A_MODULE_READ:
        if (user_range((void *)a, sizeof(struct q9a_module_read), 0)) {
            struct q9a_module_read request;
            memcpy(&request, (void *)a, sizeof(request));
            Q9X_ModDirEntry *m=module_at_index(request.index);
            if (m && request.length <= 4096) {
                if (request.offset <= m->info.size && request.length <= m->info.size - request.offset &&
                    user_range((void *)(uintptr_t)request.buffer, request.length, 1)) {
                    memcpy((void *)(uintptr_t)request.buffer, m->module + request.offset, request.length);
                    f->x[0] = 0;
                }
            }
        }
        break;
    case Q9A_MODULE: {
        Q9X_ModDirEntry *m=module_at_index(a);
        if (m && user_range((void *)b, sizeof(struct q9a_module), 1)) {
            struct q9a_module info;
            memset(&info, 0, sizeof(info));
            info.address = (uintptr_t)m->module; info.size = m->info.size;
            info.links = m->link_count; info.type = m->info.type; info.data_size = m->info.data_size;
            info.owner = read32(m->module + 8); info.access = (uint16_t)read32(m->module + 0x10);
            info.attrrev = (uint16_t)read32(m->module + 0x14);
            info.edition = m->info.edition; info.language = m->info.language;
            const char *name = Q9X_ModDirName(m);
            for (unsigned int i = 0; i < sizeof(info.name) - 1 && name[i]; i++) info.name[i] = name[i];
            memcpy((void *)b, &info, sizeof(info)); f->x[0] = 0;
        }
        break;
    }
    case Q9A_PROCESS: {
        unsigned int n = 0;
        for (unsigned int i = 0; i < MAX_PROCS; i++) {
            struct process *p = &processes[i];
            if (!p->state) continue;
            if (n++ != a || !user_range((void *)b, sizeof(struct q9a_process), 1)) continue;
            struct q9a_process info;
            memset(&info, 0, sizeof(info));
            info.pid = p->pid; info.parent = p->parent; info.owner=p->owner; info.priority=p->priority; info.queue_age=p->age;
            info.state = p == current ? Q9A_RUNNING : p->state;
            info.status = p->status; info.memory = p->stack_size + p->data_allocation_size;
            for (unsigned int j=0;j<Q9A_MAX_MEMORY_BLOCKS;j++) info.memory+=p->blocks[j].size;
            info.module_address = p->module_address;
            info.calls = p->calls; info.io_calls = p->io_calls; info.preemptions = p->preemptions;
            info.user_ticks = p->user_cycles / (counter_frequency / 100);
            info.system_ticks = p->system_cycles / (counter_frequency / 100);
            info.age_ticks = (counter() - p->created_at) / (counter_frequency / 100);
            info.last_service = p->last_service; info.read_bytes = p->read_bytes;
            info.written_bytes = p->written_bytes;
            const char *name = p->module_name;
            for (unsigned int j = 0; j < sizeof(info.name) - 1 && name[j]; j++) info.name[j] = name[j];
            memcpy((void *)b, &info, sizeof(info)); f->x[0] = 0; break;
        }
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
        q9a_puts(a ? "Rebooting.\r\n" : "Shutting down.\r\n");
        q9a_power(a ? 0x84000009 : 0x84000008); break;
    default: break;
    }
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

/* Portable OS-9 init_data, located through the module's m_exec field. */
static void read_init(void)
{
    Q9X_ModDirEntry *module;
    if (Q9X_ModDirFind(&directory, "init", Q9X_MT_SYSTEM, &module) != Q9_ERR_OK) {
        q9a_puts("Q9 ARM64: required init module not found\r\n"); q9a_kernel_fault();
    }
    if (!q9a_init_parse(module->module, &module->info, &init_config) ||
        Q9X_ModDirLinkEntry(&directory, module) != Q9_ERR_OK) {
        q9a_puts("Q9 ARM64: invalid init configuration\r\n"); q9a_kernel_fault();
    }
    startup[0]=init_config.sysgo; startup[1]=init_config.sysgo_params;
    startup[2]=init_config.system_device; startup[3]=init_config.console;
}

void q9a_start_runtime(Q9X_Arena *memory, uint64_t started, uint64_t frequency,
                       const struct q9a_boot_info *boot_info)
{
    arena = memory; boot_counter = started; counter_frequency = frequency;
    Q9X_ModDirInit(&directory, modules, MAX_MODULES);
    Q9X_ModDirEntry *kernel;
    uint32_t kernel_size = read32(q9a_kernel_module + 4);
    if (kernel_size < 88 ||
        !q9a_module_integrity(q9a_kernel_module, kernel_size) ||
        Q9X_ModDirInsert(&directory, q9a_kernel_module, kernel_size, &kernel) != Q9_ERR_OK ||
        kernel->info.type != Q9X_MT_SYSTEM ||
        Q9X_ModDirLinkEntry(&directory, kernel) != Q9_ERR_OK) q9a_kernel_fault();
    if (!inside((uintptr_t)boot_info, sizeof(*boot_info), 0x40080000, 0x180000) ||
        boot_info->magic != Q9A_BOOT_MAGIC || boot_info->count > MAX_MODULES - 1 ||
        !inside((uintptr_t)boot_info->modules, boot_info->count * sizeof(*boot_info->modules),
                0x40080000, 0x180000)) q9a_kernel_fault();
    for (uint64_t i = 0; i < boot_info->count; i++) {
        const uint8_t *m = boot_info->modules[i].start;
        uintptr_t end = (uintptr_t)boot_info->modules[i].end;
        size_t size = end >= (uintptr_t)m ? end - (uintptr_t)m : 0;
        if (!inside((uintptr_t)m, size, 0x40080000, 0x180000)) q9a_kernel_fault();
        Q9X_ModuleInfo info;
        if (size < 88 || size > UINT32_MAX || ((uintptr_t)m & 4095) ||
            boot_info->modules[i].abi != Q9A_ABI_REV ||
            !q9a_module_integrity(m, size) ||
            Q9X_ValidateModule(m, (uint32_t)size, &info) != Q9X_MODULE_OK ||
            info.size != size || (info.type != Q9X_MT_PROGRAM && info.type != Q9X_MT_SYSTEM && info.type != Q9X_MT_FILEMAN && info.type != Q9X_MT_DRIVER && info.type != Q9X_MT_DESCRIPTOR) || info.language != 1 ||
            (info.exec_offset && (info.exec_offset < 88 || (info.exec_offset & 3) || info.exec_offset >= info.name_offset)) ||
            ((info.type == Q9X_MT_PROGRAM || info.type == Q9X_MT_FILEMAN || info.type == Q9X_MT_DRIVER || info.type == Q9X_MT_DESCRIPTOR) && !info.exec_offset) ||
            info.data_size > 0x100000 ||
            (info.type==Q9X_MT_PROGRAM ? (!q9a_data_valid(m,&info) || !program_profile(m,&info)) : Q9X_ModuleRequiresRelocation(&info)) ||
            (info.type == Q9X_MT_PROGRAM && (info.stack_size < 4096 || info.stack_size > 65536)) ||
            (info.type != Q9X_MT_PROGRAM && (info.data_size || info.stack_size ||
                (info.type != Q9X_MT_DESCRIPTOR && !(info.attributes & Q9X_MA_SUPSTAT)))) ||
            Q9X_ModDirInsert(&directory, m, (uint32_t)size, 0) != Q9_ERR_OK) {
            q9a_puts("Q9 ARM64: invalid boot module\r\n"); q9a_kernel_fault();
        }
    }
    uintptr_t vectors = (uintptr_t)q9a_vectors;
    __asm__ volatile("msr vbar_el1, %0; isb" : : "r"(vectors) : "memory");
    read_init();
    start_ioman();
    struct q9a_fork_request initial={.param_size=(uint32_t)strlen(startup[1]),.path_count=3};
    if (spawn(startup[0], startup[1], &initial, 0) < 0) {
        q9a_puts("Q9 ARM64: cannot start init program\r\n"); q9a_kernel_fault();
    }
    start_ticker();
    if (!(init_config.compat&4)) {
        int error=set_wall(0,1,0,0);
        if (error && error!=-(int)Q9_ERR_NOCLK) {
            q9a_puts("Q9 ARM64: cannot initialize real-time clock\r\n"); q9a_kernel_fault();
        }
    }
    q9a_enter_user(schedule());
}
