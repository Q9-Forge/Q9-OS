.syntax unified
.arm
.text
.global q9iox_fmcall
q9iox_fmcall:
    push {r9,lr}
    mov ip,r0
    mov r0,r1
    mov r1,r2
    mov r2,r3
    mov r9,r0
    blx ip
    pop {r9,pc}
