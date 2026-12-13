/* Copied to reserved low RAM before use. No references to the old kernel,
 * old stack or literal pools: x0=source, x1=size, x2=preserved DTB. */
.section .text.update_jump,"ax"
.balign 16
.global q9_update_jump_start,q9_update_jump_end
q9_update_jump_start:
    msr daifset, #15
    msr cntp_ctl_el0, xzr
    msr cntv_ctl_el0, xzr
    /* CPU0 alone is active and DMA has stopped. Execute entirely from
     * non-cacheable staging RAM. Drain A72 L1 then unified L2 before
     * returning to the firmware cache-off contract. Never use the stack. */
    dsb sy
    mrs x6, sctlr_el1
    tbz x6, #2, disable
    mov x7, #0
level:
    msr csselr_el1, x7
    isb
    mrs x8, ccsidr_el1
    and w9, w8, #7
    add w9, w9, #4
    ubfx w10, w8, #3, #10
    clz w11, w10
way:
    ubfx w12, w8, #13, #15
    lsl w13, w10, w11
    orr w13, w13, w7
set_loop:
    lsl w14, w12, w9
    orr w14, w14, w13
    dc cisw, x14
    subs w12, w12, #1
    b.pl set_loop
    subs w10, w10, #1
    b.pl way
    dsb sy
    add w7, w7, #2
    cmp w7, #4
    b.lo level
    msr csselr_el1, xzr
disable:
    bic x6, x6, #1
    bic x6, x6, #4
    bic x6, x6, #0x1000
    dsb sy
    msr sctlr_el1, x6
    isb
    tlbi vmalle1
    dsb sy
    isb
    mov x3, #0x80000
    mov x4, x3
1:  ldrb w5, [x0], #1
    strb w5, [x3], #1
    subs x1, x1, #1
    b.ne 1b
    dsb sy
    ic iallu
    dsb sy
    isb
    mov x0, x2
    mov x1, xzr
    mov x2, xzr
    mov x3, xzr
    br x4
q9_update_jump_end:
