.section .text.boot,"ax"
.global _test
_test:
    msr daifset,#15
    mrs x0,mpidr_el1
    and x0,x0,#3
    cbnz x0,park
    mrs x0,CurrentEL
    cmp x0,#12
    b.ne el2
    mov x0,#0x501
    msr scr_el3,x0
    adr x0,el2
    msr elr_el3,x0
    mov x0,#0x3c9
    msr spsr_el3,x0
    eret
el2:
    mrs x0,CurrentEL
    cmp x0,#8
    b.ne el1
    mov x0,#0x80000000
    msr hcr_el2,x0
    mov x0,#3
    msr cnthctl_el2,x0
    adr x0,el1
    msr elr_el2,x0
    mov x0,#0x3c5
    msr spsr_el2,x0
    eret
el1:
    mov x0,#0x700000
    mov sp,x0
#ifdef TEST_MMU
    bl test_mmu
    cbz x0,passed
    mov x3,x0
    mov x2,#0x26
    movk x2,#2,lsl #16
    stp x2,x3,[sp,#-16]!
    mov x0,#0x20
    mov x1,sp
    hlt #0xf000
passed:
#endif
    ldr x0,=q9_update_jump_start
    ldr x1,=q9_update_jump_end
    mov x2,#0xf00000
copy_jump:
    ldrb w3,[x0],#1
    strb w3,[x2],#1
    cmp x0,x1
    b.lo copy_jump
    mov x2,#0xe00000
    mov x3,#0x1234
    str x3,[x2]
    dsb sy
    ic iallu
    dsb sy
    isb
    ldr x0,=payload
    ldr x1,=payload_end
    sub x1,x1,x0
    mov x4,#0xf00000
    br x4
park: wfe
    b park
.section .payload,"ax"
payload:
    mrs x5,sctlr_el1
    mov x6,#0x1005
    tst x5,x6
    b.ne failure
    mov x4,#0xe00000
    cmp x0,x4
    b.ne failure
    orr x4,x1,x2
    orr x4,x4,x3
    cbnz x4,failure
    ldr x4,[x0]
    mov x5,#0x1234
    cmp x4,x5
    b.ne failure
    mrs x4,CurrentEL
    cmp x4,#4
    b.ne failure
    adr x4,payload
    mov x5,#0x80000
    cmp x4,x5
    b.ne failure
    /* Verify every byte landed at the destination, including odd tail bytes. */
    mov x5,#0x800000
    adr x6,payload_end
compare:
    ldrb w7,[x4],#1
    ldrb w8,[x5],#1
    cmp w7,w8
    b.ne failure
    cmp x4,x6
    b.lo compare
    mov x3,#0
    b finish
failure:
    mov x3,#1
finish:
    sub sp,sp,#16
    mov x2,#0x26
    movk x2,#2,lsl #16
    stp x2,x3,[sp]
    mov x0,#0x20
    mov x1,sp
    hlt #0xf000
    b finish
    .byte 1,2,3
payload_end:
