// Shared Xtensa Q9 system-call trampoline for session programs and Q9-Tools.
.text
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
