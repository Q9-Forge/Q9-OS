.text
.balign 4
.global mod_entry
mod_entry:
    mov a12,a3
    mov a4,a2
    mov a2,a3
    mov a3,a4
    call0 q9_main
    call0 q9_exit
1:  j 1b
.balign 4
.global q9rt_syscall
q9rt_syscall:
    addi a1,a1,-16
    s32i a2,a1,0
    movi a3,255
    syscall
    l32i a2,a1,0
    l32i a2,a2,4
    addi a1,a1,16
    ret
