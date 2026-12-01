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

#include "process.h"
extern void q9a_puts(const char *);
extern int q9a_getchar(void);
extern void q9a_power(uint64_t);
extern void q9a_vectors(void);
extern void q9a_switch_fiber(struct q9a_fiber *,const struct q9a_fiber *);
extern void q9a_enter_user(struct frame *) __attribute__((noreturn));
extern const uint8_t q9a_kernel_module[];
static Q9X_Arena *arena;
static Q9X_ModDir directory;
#define INITIAL_MODULE_SLOTS 64U
struct module_state { uint16_t retained; uint8_t debit, pinned; };
static Q9X_ModDirEntry initial_modules[INITIAL_MODULE_SLOTS], *modules=initial_modules;
static struct module_state initial_module_state[INITIAL_MODULE_SLOTS], *module_state=initial_module_state;
static void *module_storage;
static struct process **processes, *current, *retired_current;
static unsigned int process_capacity;
struct process_queue { struct process *head, *tail; };
static struct process_queue process_queues[Q9A_SUSPENDED+1];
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
    for(struct module_reference *ref=current->module_links;ref;ref=ref->next) {
        const Q9X_ModDirEntry *m=&modules[ref->slot];
        if(ref->count && m->module && inside(p,n,(uintptr_t)m->module,m->info.size)) return 1;
    }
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

/* PID indexes remain stable while descriptors and the table grow independently. */
static struct process *find_process(uint32_t pid)
{ return pid && pid<=process_capacity ? processes[pid-1] : 0; }

#include "process_queue.h"

#include "process_table.h"

/* Common system-state I/O service entry. EL0 requests reach this after range
   checks; bootstrap I$Open uses trusted init strings and the same dispatcher. */
static int64_t io_service(const struct q9a_io_request *request)
{
    struct q9a_io_request tagged=*request;
    if(current && request->pid==current->pid) tagged.token=current->service_token;
    return io.dispatch(io_state,&tagged);
}

#include "module_loader.h"

#include "process_lifecycle.h"

#include "process_signals.h"

#include "process_scheduler.h"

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
    for (unsigned int i = 0; i < directory.capacity; i++) if (modules[i].module == view->image) {
        Q9X_ModDirUnlink(&directory, &modules[i]); return;
    }
}
static void start_ioman(void)
{
    struct q9a_io_dependencies deps = {.switch_fiber=q9a_switch_fiber,.counter=counter,.allocate=system_allocate, .release=system_release, .link_module = link_io_module,
        .unlink_module = unlink_io_module, .driver_state = driver_state, .driver_size = sizeof(driver_state),
        .console_state = scf_state, .remote_state = remote_state, .remote_size = sizeof(remote_state),
        .transport_state = transport_state, .transport_size = sizeof(transport_state), .path_limit = init_config.paths};
    Q9X_ModDirEntry *m = require_io_module(init_config.ioman, Q9X_MT_SYSTEM);
    q9a_io_init init = (q9a_io_init)(uintptr_t)(m->module + m->info.exec_offset);
    if (init(io_state, sizeof(io_state), &deps, &io) || io.abi != Q9A_IO_ABI ||
        !ticker_function((uintptr_t)io.fork, m) || !ticker_function((uintptr_t)io.exit, m) ||
        !ticker_function((uintptr_t)io.cancel, m) || !ticker_function((uintptr_t)io.dispatch, m) || !ticker_function((uintptr_t)io.poll,m) ||
        !ticker_function((uintptr_t)io.ready,m) || !ticker_function((uintptr_t)io.interrupt,m) || !ticker_function((uintptr_t)io.abandon,m)) {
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
    int retry=current->io_pending==2;
    if(retry) { current->last_service=frame->x[8];current->service_token=current->io_request.token;current->io_pending=0; }
    if ((syndrome >> 26) == 0x15 && !retry) {
        current->calls++;current->service_token=current->calls; current->last_service = frame->x[8];
        if (frame->x[8] == Q9A_READ || frame->x[8] == Q9A_WRITE || (frame->x[8] >= Q9A_I_DUP && frame->x[8] <= Q9A_I_CLOSE)) current->io_calls++;
    }
    struct frame original=*frame;
    current->frame = original;
    set_state(current,Q9A_RUNNING);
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
            current->io_request = r; current->io_request.token=current->service_token;current->io_pending = 1; current->io_legacy = 0; current->read_events = 0;
            set_state(current,Q9A_READING);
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
            f->x[0] = (uint64_t)(n==Q9A_IO_AGAIN?n:n<0?-1:n);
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
            current->io_request = r; current->io_request.token=current->service_token;current->io_pending = 1; current->io_legacy = 1;
            current->read_events = (uint32_t)a; set_state(current,Q9A_READING);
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
        if (!target || target->state==Q9A_ZOMBIE || (operation==Q9A_APROC && target==current)) break;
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
        if(!size && reclaim_modules()) size=Q9X_ArenaLargestFree(arena);
        if(!size) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MEMFUL; break; }
        void *address=0;
        uint32_t error=module_alloc(&size,&address);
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
        target->priority=target->age=(uint16_t)b;
        if(target->state==Q9A_READY) set_state(target,Q9A_READY);
        f->x[0]=0; break;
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
            /* Retried disk loads own a temporary path and pending request.
               Cancel old reads once; close surplus paths before acquisition. */
            if(!retry) io.cancel(io_state,current->pid);
            for (unsigned int i=request.path_count;!current->module_file && i<32;i++) {
                struct q9a_io_request close={.service=Q9A_I_CLOSE,.pid=current->pid,.path=i};
                int64_t closed=io_service(&close);
                if(closed==Q9A_IO_AGAIN) { f->x[0]=(uint64_t)(int64_t)Q9A_IO_AGAIN;break; }
            }
            if((int64_t)f->x[0]==Q9A_IO_AGAIN) break;
            Q9X_ModDirEntry *module=0;current->chain_loading=1;
            uint32_t error=find_program(name,1,&module);current->chain_loading=0;
            if(error==256) { f->x[0]=(uint64_t)(int64_t)Q9A_IO_AGAIN;break; }
            if (error) { end_process(current,error); break; }
            (void)unlink_module(current->module); current->module=0;
            free_process_memory(current);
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
        if((retain || (operation==Q9A_LOAD && (b&Q9A_LOAD_STICKY))) && !superuser(current->owner)) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT; break; }
        struct module_reference *spare=0;
        if(!retain && !(spare=system_allocate(sizeof(*spare)))) {
            f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MEMFUL; break;
        }
        uint32_t error;
        if (operation==Q9A_LOAD) {
            error=load_module_file(name,(uint32_t)b&~Q9A_LOAD_KEEP,&module);
        }
        else {
            error=Q9X_ModDirFind(&directory,name,(uint16_t)(selector>>8),&module);
            if(!error && (selector&255) && (selector&255)!=module->info.language) error=Q9_ERR_MNF;
            if(!error) error=link_module(module);
        }
        if(error) {
            if(spare) system_release(spare,sizeof(*spare));
            f->x[0]=(uint64_t)(int64_t)-(int)error; break;
        }
        if(retain) module_state[module-modules].retained++;
        else {
            uint32_t slot=(uint32_t)(module-modules);
            struct module_reference *ref=current->module_links;
            while(ref && ref->slot!=slot) ref=ref->next;
            if(ref) { ref->count++; system_release(spare,sizeof(*spare)); }
            else { spare->slot=slot; spare->count=1; spare->next=current->module_links; current->module_links=spare; }
        }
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
        struct module_reference **previous=&current->module_links;
        while(*previous && (*previous)->slot!=(uint32_t)(module-modules)) previous=&(*previous)->next;
        if(*previous) {
            struct module_reference *ref=*previous;
            if(!--ref->count) { *previous=ref->next; system_release(ref,sizeof(*ref)); }
        }
        else if(operation==Q9A_UNLOAD && superuser(current->owner) && module_state[module-modules].retained)
            module_state[module-modules].retained--;
        else {
            if(operation==Q9A_UNLOAD || sticky_module(module)) {
                if (module->link_count || (module->info.type!=Q9X_MT_PROGRAM &&
                    !(module->group && module->info.type==Q9X_MT_DATA)))
                    f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MODBSY;
                else if (!superuser(current->owner)) f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT;
                else if (sticky_module(module)) f->x[0]=(uint64_t)(int64_t)-(int)unload_idle_sticky(module);
                else if (module->group) f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MODBSY;
                else { retire_boot_program(module); f->x[0]=0; }
            }
            break;
        }
        int was_boot_program=!module->group && module->info.type==Q9X_MT_PROGRAM;
        uint32_t error=unlink_module(module);
        if(!error && operation==Q9A_UNLOAD && was_boot_program && !module->link_count && !sticky_module(module))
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
            current->frame=saved->frame; set_state(current,saved->state==Q9A_READY?Q9A_RUNNING:saved->state);

            current->io_request=saved->request; current->io_pending=saved->pending;
            current->io_legacy=saved->legacy; current->read_events=saved->events;
            if (current->signal_mask) current->signal_mask--;
            if (current->state==Q9A_READING && current->read_events==Q9A_READ_NOTIFY_CHILD && finished_child(current,0)) {
                io.cancel(io_state,current->pid);
                if(current->io_pending==2) current->frame.pc+=4;
                current->frame.x[0]=(uint64_t)(int64_t)Q9A_READ_CHILD;
                current->io_pending=current->read_events=0; set_state(current,Q9A_RUNNING);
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
        for (unsigned int i=0;i<process_capacity;i++)
            if (processes[i] && processes[i]->parent==current->pid && (!a || processes[i]->pid==a)) children++;
        f->x[0]=(uint64_t)(int64_t)-226;
        if (!children) break;
        if (current->signal_count) {
            f->x[0]=(uint64_t)(int64_t)(current->wait_id ? -233 : 0);
            if (current->wait_id) f->x[1]=current->signals[current->signal_head];
            f->x[2]=wait_remaining(current); break;
        }
        if (!collect(current,(uint32_t)a)) {
            f->x[0]=0;
            if (b!=Q9A_WAIT_NOHANG) { current->waiting=(uint32_t)a; set_state(current,Q9A_WAITING); }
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
            else { current->wake=delay==UINT64_MAX ? UINT64_MAX : ticks()+delay; set_state(current,Q9A_SLEEPING); }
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
            for (unsigned int i=0;i<process_capacity;i++) {
                struct process *p=processes[i];
            if(!p) continue;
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
            info.links = (uint32_t)module_links(m); info.type = m->info.type; info.data_size = m->info.data_size;
            info.owner = read32(m->module + 8); info.access = (uint16_t)read32(m->module + 0x10);
            info.attrrev = (uint16_t)((read32(m->module+0x14)&255U) | (uint32_t)m->info.attributes<<8);
            info.edition = m->info.edition; info.language = m->info.language;
            const char *name = Q9X_ModDirName(m);
            for (unsigned int i = 0; i < sizeof(info.name) - 1 && name[i]; i++) info.name[i] = name[i];
            memcpy((void *)b, &info, sizeof(info)); f->x[0] = 0;
        }
        break;
    }
    case Q9A_PROCESS: {
        unsigned int n = 0;
        for (unsigned int i = 0; i < process_capacity; i++) {
            struct process *p = processes[i];
            if(!p) continue;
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
        } else if(operation==Q9A_FORK || operation==Q9A_CHAIN) {
            current->io_request.buffer=original.x[0];current->io_request.count=sizeof(struct q9a_fork_request);
        }
        if(operation!=Q9A_READ) current->read_events=0;
        current->io_pending=2;set_state(current,Q9A_READING);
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
    Q9X_ModDirInit(&directory, modules, INITIAL_MODULE_SLOTS);
    Q9X_ModDirEntry *kernel;
    uint32_t kernel_size = read32(q9a_kernel_module + 4);
    if (kernel_size < 88 ||
        !q9a_module_integrity(q9a_kernel_module, kernel_size) ||
        Q9X_ModDirInsert(&directory, q9a_kernel_module, kernel_size, &kernel) != Q9_ERR_OK ||
        kernel->info.type != Q9X_MT_SYSTEM ||
        Q9X_ModDirLinkEntry(&directory, kernel) != Q9_ERR_OK) q9a_kernel_fault();
    if (!inside((uintptr_t)boot_info, sizeof(*boot_info), 0x40080000, 0x180000) ||
        boot_info->magic != Q9A_BOOT_MAGIC || boot_info->count > 0x180000/sizeof(*boot_info->modules) ||
        !inside((uintptr_t)boot_info->modules, boot_info->count * sizeof(*boot_info->modules),
                0x40080000, 0x180000)) q9a_kernel_fault();
    if(reserve_module_slots((uint32_t)boot_info->count)) q9a_kernel_fault();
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
