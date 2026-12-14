.syntax unified
.arm
.section .text.entry,"ax"
.global mod_entry
mod_entry:
    bic sp,sp,#7
    mov r9,r1
    mov r2,r0
    mov r0,r1
    mov r1,r2
    bl q9_main
    bl q9_exit
1:  b 1b
.text
.global q9rt_syscall
q9rt_syscall:
    push {r0,lr}
    svc #0x80
    pop {r0,lr}
    ldr r0,[r0,#4]
    bx lr
