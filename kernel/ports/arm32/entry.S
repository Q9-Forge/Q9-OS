.syntax unified
.arm
.section .text.boot,"ax"
.global q9a_kernel_entry
q9a_kernel_entry:
    /* r0 is the boot stream length, r1 selects normal or recovery mode. */
    mov r4, r0
    mov r5, r1
    ldr r0, =__data_load
    ldr r1, =__data_start
    ldr r2, =__data_end
0:  cmp r1, r2
    ldrlo r3, [r0], #4
    strlo r3, [r1], #4
    blo 0b
    cpsid if, #0x1f
    ldr sp, =__stack_top
    ldr r0, =__bss_start
    ldr r1, =__bss_end
    mov r2, #0
1:  cmp r0, r1
    strlo r2, [r0], #4
    blo 1b
    mov r0, r4
    mov r1, r5
    bl zero_boot
halt:
    b halt

/* Firmware enters with low exception vectors and caches disabled. */
.global Q9X_PortTrapInit
Q9X_PortTrapInit:
    adr r0, vectors
    mov r1, #0
1:  ldr r2, [r0], #4
    str r2, [r1], #4
    cmp r1, #64
    blo 1b
    mcr p15, 0, r1, c7, c10, 0
    mcr p15, 0, r1, c7, c10, 4
    mcr p15, 0, r1, c7, c5, 0
    mcr p15, 0, r1, c7, c5, 4
    bx lr
vectors:
    .rept 8
    ldr pc, [pc, #24]
    .endr
    .word halt, undef_entry, svc_entry, prefetch_entry, data_entry, halt, irq_entry, halt

/* Save the return pair on the interrupted SYS stack. No banked stack
 * is used. Align the C call even when IRQ interrupts a leaf function. */
.macro save
    srsdb sp!, #0x1f
    cpsid i, #0x1f
    push {r0-r12,lr}
    sub sp, sp, #64
.endm
undef_entry:
    sub lr, lr, #4
    save
    mov r1, #6
    b dispatch
prefetch_entry:
    sub lr, lr, #4
    b fault_entry
data_entry:
    sub lr, lr, #8
fault_entry:
    save
    mov r1, #14
    b dispatch
irq_entry:
    sub lr, lr, #4
    save
    mov r1, #0x40
    b dispatch
svc_entry:
    save
    ldr r1, [sp,#120]
    ldrb r1, [r1,#-4]
dispatch:
    mov r0, sp
    bic sp, sp, #7
    bl arm_dispatch
    mov sp, r0
    add sp, sp, #64
    pop {r0-r12,lr}
    rfeia sp!

.global Q9X_TaskExitStub
Q9X_TaskExitStub:
    cpsid i
    bl Q9X_TaskExitCurrent
    svc #0x81
    b halt
.global Q9X_SysCallEntry
Q9X_SysCallEntry:
    b Q9X_SvcFromSystem
.global Q9X_HookNop
Q9X_HookNop:
    mov r0, #0
    bx lr
.global Q9X_HookUnknown
Q9X_HookUnknown:
    mov r0, #0xd0
    bx lr

/* Relocate this leaf to the page above the staged image. From the
 * first store onward no code, data or stack in the old kernel is safe. */
.section .text.update_jump,"ax"
.balign 4
.global zero_jump_start,zero_jump_end
zero_jump_start:
    cpsid if
    /* Entire handoff executes from identity-mapped, uncached RAM. */
    mov r3, #0
    mcr p15, 0, r3, c7, c10, 0
    mcr p15, 0, r3, c7, c10, 4
    mrc p15, 0, ip, c1, c0, 0
    bic ip, ip, #5
    bic ip, ip, #0x1800
    mcr p15, 0, ip, c1, c0, 0
    mcr p15, 0, r3, c7, c5, 4
    mcr p15, 0, r3, c8, c7, 0
    mcr p15, 0, r3, c7, c6, 0
    mov r3, r2
1:  ldrb ip, [r0], #1
    strb ip, [r2], #1
    subs r1, r1, #1
    bne 1b
    mov r0, #0
    mcr p15, 0, r0, c7, c10, 4
    mcr p15, 0, r0, c7, c5, 0
    mcr p15, 0, r0, c7, c5, 6
    mcr p15, 0, r0, c7, c5, 4
    bx r3
zero_jump_end:

/* AAPCS kernel entry, static base, arguments -> module(static base, ...).
 * r9 is callee-saved and is also the module's private GOT base. */
.macro native_call name, nargs
.section .text.\name,"ax"
.global \name
.type \name, %function
\name:
    push {r9, lr}
    mov ip, r0
    mov r9, r1
    mov r0, r1
    mov r1, r2
    .if \nargs >= 3
    mov r2, r3
    .endif
    .if \nargs == 4
    ldr r3, [sp, #8]
    .endif
    blx ip
    pop {r9, pc}
.size \name, .-\name
.endm
native_call Q9X_NativeModuleEntry, 2
native_call Q9X_NativeService, 4
native_call Q9X_NativeIrq, 4
native_call Q9X_NativeTrap, 3
native_call Q9X_NativeTrapSetup, 4
