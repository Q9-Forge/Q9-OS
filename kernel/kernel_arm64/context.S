/* AArch64 synchronous/IRQ entry. Frame layout matches runtime.c. */
.section .text
.macro SAVE_FRAME
    sub sp, sp, #272
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x19, [sp, #144]
    stp x20, x21, [sp, #160]
    stp x22, x23, [sp, #176]
    stp x24, x25, [sp, #192]
    stp x26, x27, [sp, #208]
    stp x28, x29, [sp, #224]
    str x30, [sp, #240]
    mrs x1, sp_el0
    str x1, [sp, #248]
    mrs x1, elr_el1
    str x1, [sp, #256]
    mrs x1, spsr_el1
    str x1, [sp, #264]
.endm
.balign 2048
.global q9a_vectors
q9a_vectors:
.macro VECTOR target
    b \target
    .balign 128
.endm
    VECTOR q9a_unexpected
    VECTOR q9a_unexpected
    VECTOR q9a_unexpected
    VECTOR q9a_unexpected
    VECTOR q9a_unexpected
    VECTOR q9a_irq_entry
    VECTOR q9a_unexpected
    VECTOR q9a_unexpected
    VECTOR q9a_sync
    VECTOR q9a_irq_entry
    VECTOR q9a_unexpected
    VECTOR q9a_unexpected
    VECTOR q9a_unexpected
    VECTOR q9a_unexpected
    VECTOR q9a_unexpected
    VECTOR q9a_unexpected
q9a_sync:
    SAVE_FRAME
    mov x0, sp
    mrs x1, esr_el1
    bl q9a_exception
    b q9a_copy_frame
q9a_irq_entry:
    SAVE_FRAME
    mov x0, sp
    bl q9a_interrupt
    b q9a_copy_frame
.global q9a_enter_user
q9a_enter_user:
    ldr x1, =__stack_top
    mov sp, x1
    sub sp, sp, #272
q9a_copy_frame:
    mov x1, sp
    mov x2, #17
1:
    ldp x3, x4, [x0], #16
    stp x3, x4, [x1], #16
    subs x2, x2, #1
    b.ne 1b
    ldr x0, [sp, #248]
    msr sp_el0, x0
    ldr x0, [sp, #256]
    msr elr_el1, x0
    ldr x0, [sp, #264]
    msr spsr_el1, x0
    ldp x0, x1, [sp, #0]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldp x16, x17, [sp, #128]
    ldp x18, x19, [sp, #144]
    ldp x20, x21, [sp, #160]
    ldp x22, x23, [sp, #176]
    ldp x24, x25, [sp, #192]
    ldp x26, x27, [sp, #208]
    ldp x28, x29, [sp, #224]
    ldr x30, [sp, #240]
    add sp, sp, #272
    eret
q9a_unexpected:
    bl q9a_kernel_fault
2:  wfe
    b 2b

/* Callee-saved EL1 context switch. DAIF remains masked in both continuations. */
.global q9a_switch_fiber
q9a_switch_fiber:
    stp x19, x20, [x0, #0]
    stp x21, x22, [x0, #16]
    stp x23, x24, [x0, #32]
    stp x25, x26, [x0, #48]
    stp x27, x28, [x0, #64]
    stp x29, x30, [x0, #80]
    mov x9, sp
    str x9, [x0, #96]
    ldp x19, x20, [x1, #0]
    ldp x21, x22, [x1, #16]
    ldp x23, x24, [x1, #32]
    ldp x25, x26, [x1, #48]
    ldp x27, x28, [x1, #64]
    ldp x29, x30, [x1, #80]
    ldr x9, [x1, #96]
    mov sp, x9
    ldr x0, [x1, #104]
    ret
