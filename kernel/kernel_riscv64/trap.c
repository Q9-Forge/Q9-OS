/* Translate the RV64 machine trap CSRs into the shared 64-bit runtime path. */
#include "../kernel_common/native/process.h"

extern struct frame *q9a_exception(struct frame *,uint64_t);
extern struct frame *q9a_interrupt(struct frame *);
extern void q9a_kernel_fault(void) __attribute__((noreturn));

struct frame *q9a_rv64_dispatch(struct frame *frame,uint64_t cause)
{
    if (cause >> 63) {
        uint64_t interrupt = cause & ~(UINT64_C(1) << 63);
        if (interrupt == 7U) return q9a_interrupt(frame); /* machine timer */
        q9a_kernel_fault();
    }
    if (cause == 8U) { /* environment call from U-mode */
        frame->pc += 4U;
        return q9a_exception(frame,cause);
    }
    return q9a_exception(frame,cause);
}
