/* Service modules expose their dispatch/state at offset zero. The private
 * GOT follows that region. Each module boundary must preserve caller r9. */
.syntax unified
.arm
.section .text.entry,"ax"
.global mod_entry
.macro gate symbol
    push {r9,lr}
    mov r9, r0
    bl \symbol
    pop {r9,pc}
.endm
mod_entry:
    gate Q9_START
#ifdef Q9_IOMAN
.global q9iox_service_entry
q9iox_service_entry:
    gate q9iox_service
#endif
