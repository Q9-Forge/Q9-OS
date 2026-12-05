/* Copied to reserved low RAM before use. No references to the old kernel,
 * old stack or literal pools: x0=source, x1=size, x2=preserved DTB. */
.section .text.update_jump,"ax"
.balign 16
.global q9_update_jump_start,q9_update_jump_end
q9_update_jump_start:
    msr daifset, #15
    msr cntp_ctl_el0, xzr
    msr cntv_ctl_el0, xzr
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
