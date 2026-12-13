/* The RV64 QEMU port does not yet expose a hardware-trigger debugger ABI. */
struct frame *q9a_debug_restore(struct frame *frame) { return frame; }
static void debug_stop(struct process *p,unsigned reason,uint64_t syndrome)
{ (void)p; (void)reason; (void)syndrome; }
static int64_t debug_service(uintptr_t pointer,uint64_t size)
{ (void)pointer; (void)size; return -(int64_t)Q9_ERR_UNKSVC; }
