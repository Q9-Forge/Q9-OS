/* SysV callee saves. saved[11] and argument also seed a new IOMan fiber. */
.text
.global q9a_switch_fiber
q9a_switch_fiber:
    mov %rbx,0(%rdi)
    mov %rbp,8(%rdi)
    mov %r12,16(%rdi)
    mov %r13,24(%rdi)
    mov %r14,32(%rdi)
    mov %r15,40(%rdi)
    lea resume(%rip),%rax
    mov %rax,88(%rdi)
    mov %rsp,96(%rdi)
    mov 0(%rsi),%rbx
    mov 8(%rsi),%rbp
    mov 16(%rsi),%r12
    mov 24(%rsi),%r13
    mov 32(%rsi),%r14
    mov 40(%rsi),%r15
    mov 96(%rsi),%rsp
    mov 104(%rsi),%rdi
    cmp 88(%rsi),%rax
    je resume
    call *88(%rsi)
    ud2
resume:
    ret

/* Normalize hardware error codes before saving the SysV registers. */
.macro vector n
.balign 16
.if !(\n==8 || (\n>=10 && \n<=14) || \n==17 || \n==21 || \n==29 || \n==30)
    pushq $0
.endif
    pushq $\n
    jmp trap
.endm
.balign 16
.global q9a_vectors
q9a_vectors:
.irp v,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,128
    vector \v
.endr
trap:
    cld
    push %r11
    push %r15
    push %r14
    push %r13
    push %r12
    push %rbp
    push %rax
    push %rbx
    push %r10
    push %r9
    push %r8
    push %rcx
    push %rdx
    push %rsi
    push %rdi
    testb $3,144(%rsp)
    jnz from_user
    mov %rsp,%rbx
    mov %rsp,%rdi
    and $-16,%rsp
    call pc_dispatch
    mov %rbx,%rsp
    pop %rdi
    pop %rsi
    pop %rdx
    pop %rcx
    pop %r8
    pop %r9
    pop %r10
    pop %rbx
    pop %rax
    pop %rbp
    pop %r12
    pop %r13
    pop %r14
    pop %r15
    pop %r11
    add $16,%rsp
    iretq
from_user:
    mov %rsp,%rdi
    and $-16,%rsp
    call pc_dispatch
    mov %rax,%rdi
.global q9a_enter_user
q9a_enter_user:
    /* Per-process data pointer, independent of compiler register allocation. */
    mov 224(%rdi),%rax
    mov %rax,%rdx
    shr $32,%rdx
    mov $0xc0000101,%ecx
    wrmsr
    pushq $27
    pushq 248(%rdi)
    mov 264(%rdi),%rax
    and $0xcd5,%eax
    or $0x202,%eax
    push %rax
    pushq $35
    pushq 256(%rdi)
    mov 8(%rdi),%rsi
    mov 16(%rdi),%rdx
    mov 24(%rdi),%rcx
    mov 32(%rdi),%r8
    mov 40(%rdi),%r9
    mov 48(%rdi),%r10
    mov 56(%rdi),%rbx
    mov 64(%rdi),%rax
    mov 72(%rdi),%rbp
    mov 80(%rdi),%r12
    mov 88(%rdi),%r13
    mov 96(%rdi),%r14
    mov 216(%rdi),%r15
    mov 240(%rdi),%r11
    mov (%rdi),%rdi
    iretq
