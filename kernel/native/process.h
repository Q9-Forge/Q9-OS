/* Kernel-owned native process descriptor and saved execution contexts. */
#ifndef Q9A_PROCESS_H
#define Q9A_PROCESS_H
#include "abi.h"
#include "io.h"
#include "q9k_moddir.h"
#include "../core/scheduler.h"
/* General registers, then the FP/SIMD state of EL0: fpcr, fpsr and q0-q31 (two 64-bit halves
   each). context.S saves and restores all of it on every exception (FRAME_* offsets there). */
struct frame { uint64_t x[31], sp, pc, pstate; uint64_t fpcr, fpsr; uint64_t q[64]; };
_Static_assert(sizeof(struct frame) == 800, "context.S frame layout (FRAME_SIZE)");
#define MAX_SIGNALS 32
#define MAX_INTERCEPT_DEPTH 4
struct intercept_context {
    struct frame frame;
    struct q9a_io_request request;
    uint32_t state, pending, legacy, events;
};
#include "../core/q9k_services.h"
struct process {
    union {
        struct q9_sched_node queue_node;
        struct {
            struct q9_sched_link link;
            uint16_t priority, age;
            uint64_t deadline;
        };
    };
    struct frame frame;
    uint32_t pid, parent, state, status, waiting, read_events, slice_remaining;
    uint32_t debugger,debug_stopped,debug_reason,debug_saved_state;
    uint32_t debug_step,debug_skip,debug_continue,debug_syscall;
    uint64_t debug_syndrome,debug_far,debug_breakpoints[4];
    uint32_t owner;
    uint64_t wake, wait_deadline;
    uint32_t wait_ticks, wait_id, exit_signal;
    uint32_t signals[MAX_SIGNALS], signal_mask, signal_depth;
    Q9_SignalQueue signal_queue;
    uintptr_t intercept, intercept_data, intercept_return;
    struct intercept_context intercepts[MAX_INTERCEPT_DEPTH];
    struct q9a_io_request io_request;
    uint64_t service_token;
    struct module_file *module_file;
    unsigned int chain_loading;
    uint32_t io_pending, io_legacy;
    unsigned char input_byte;
    void *stack, *data_allocation;
    uint8_t *data;
    uint8_t *image;
    size_t stack_size, data_allocation_size, data_size, image_size;
    Q9_MemoryBlock blocks[Q9A_MAX_MEMORY_BLOCKS];
    uint64_t calls, io_calls, user_cycles, system_cycles, preemptions, created_at, last_service, read_bytes, written_bytes;
    Q9X_ModDirEntry *module;
    uintptr_t module_address;
    char module_name[32];
};
#endif
