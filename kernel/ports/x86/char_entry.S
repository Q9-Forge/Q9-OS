/* Character driver module entry for the 32-bit SCF dispatch ABI. */
#define Q9_DRIVER_DATA Q9_CHAR_BYTES
#define Q9_DISPATCH_MAGIC 0x51395344
#include "dispatch_entry.inc"

#ifdef Q9_CHAR_IRQ
#include "q9k_osglob.h"
// Function:     char_irq_stub
// Description:  Hardware IRQ entry invoked by kernel Q9X_NativeIrq with EAX = EBX = statics.
// Parameter:    EAX, EBX                         driver context
// Return:       EAX - 0 (claimed) or Q9_ERR_NOTME (0xB0)
//-------------------------------------------------------------------------------------------------
    .globl char_irq_stub
    .hidden char_irq_stub
char_irq_stub:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    pushl %ebx                          /* arg 1: driver context */
    call q9_uart_interrupt
    addl $4, %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     char_kcall
// Description:  Issue a kernel service call from system state via system globals OG_SYSCALL.
// Parameter:    4(%esp)                          parameter block (cdecl)
// Return:       EAX - error number
//-------------------------------------------------------------------------------------------------
    .globl char_kcall
    .hidden char_kcall
char_kcall:
    pushl %ebx
    movl 8(%esp), %eax
    movl %fs:0, %ebx
    call *Q9X_OG_SYSCALL(%ebx)
    popl %ebx
    ret

#endif
    .balign 4
fn_offsets:
    .long char_attach - mod_start
    .long char_detach - mod_start
    .long char_read - mod_start
    .long char_write - mod_start
    .long char_ready - mod_start
fn_end:
mod_end:
