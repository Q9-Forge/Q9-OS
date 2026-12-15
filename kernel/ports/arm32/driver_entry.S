/* AAPCS puts the operation in r2:r3 and the last two arguments on the stack.
 * Establish the driver's private GOT even on nested WinMan -> display calls. */
.syntax unified
.arm
.section .text.entry,"ax"
.global mod_entry
.type mod_entry,%function
mod_entry:
    push {r9, lr}
    mov r9, r0
    ldr r1, [sp, #8]
    ldr ip, [sp, #12]
    push {r1, ip}
    bl q9a_driver_dispatch
    add sp, sp, #8
    pop {r9, pc}
