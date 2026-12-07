/* ARM64 execution layer: EL0 processes, timer-preemptive scheduling and Q9 modules. */
#include "abi.h"
#include "boot_environment.h"
#include "boot_info.h"
#include "system.h"
#include "sleep.h"
#include "scheduler.h"
#include "init.h"
#include "rfm.h"
#include "io.h"
#include "module_format.h"
#include "module_native.h"
#include "process_data.h"
#include "drivers/profile.h"
#include "q9x86_arena.h"
#include "q9x86_moddir.h"
#include "q9x86_errno.h"
#include "q9x86_string.h"

#include "process.h"
#include "debug_abi.h"
static void debug_stop(struct process *,unsigned,uint64_t);
extern void q9a_puts(const char *);
extern void q9a_early_putchar(unsigned char);
extern const void *q9a_boot_context(void);
extern void q9a_set_console(void (*)(void *,unsigned char),void *);
extern void q9a_power(uint64_t);
extern void q9a_idle(void);
extern int q9a_firmware_call(volatile uint32_t *);
extern const struct q9a_boot_environment *q9a_environment(void);
extern void q9a_platform_set(const struct q9a_platform_ops *);
extern void q9a_vectors(void);
extern void q9a_switch_fiber(struct q9a_fiber *,const struct q9a_fiber *);
extern void q9a_enter_user(struct frame *) __attribute__((noreturn));
extern const uint8_t q9a_kernel_module[];
static Q9X_Arena *arena;
static Q9X_ModDir directory;
#define INITIAL_MODULE_SLOTS 64U
struct module_state { uint16_t explicit_links; uint8_t debit, pinned; };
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
static const char *startup[4];
static Q9X_InitConfig init_config;
static struct q9a_io_ops io;
static unsigned char io_state[Q9A_IO_STATE_SIZE] __attribute__((aligned(16)));
static uint64_t clock_ticks, tick_deadline;
void q9a_kernel_fault(void) __attribute__((noreturn));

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

/* Shared module bytes and explicit unlink use the same header read policy. */
static int module_readable(const Q9X_ModDirEntry *module,uint32_t caller)
{
    uint32_t owner=q9a_read32(module->module+8),access=q9a_read16(module->module+16);
    unsigned shift=caller==owner?0:(caller>>16)==(owner>>16)?4:8;
    return !(caller>>16) || (access&(1U<<shift));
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
    for(unsigned int i=0;i<directory.capacity;i++) {
        const Q9X_ModDirEntry *m=&modules[i];
        if(m->module && module_state[i].explicit_links &&
           inside(p,n,(uintptr_t)m->module,m->info.size)) {
            return module_readable(m,current->owner);
        }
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

#include "runtime_devices.h"

#include "runtime_clock.h"

#include "process_debug.h"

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

#include "syscall_dispatch.h"

#include "runtime_boot.h"
