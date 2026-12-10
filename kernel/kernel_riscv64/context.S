/* RV64 M-mode traps use the same logical 800-byte frame as the 64-bit kernel.
   x[0..3] are a0..a3, x[8] is a7, x[28] is s11 (Q9 data base), x[30] is ra. */
.equ FRAME_SIZE, 800
.equ FRAME_Q, 288

.section .text.trap, "ax"
.balign 4
.globl q9a_vectors
q9a_vectors:
    j q9a_trap_entry

.type q9a_trap_entry, @function
q9a_trap_entry:
    /* mscratch always contains the kernel stack top. Swap stacks on every trap;
       the interrupted SP is retained in mscratch and recorded in the frame. */
    csrrw sp, mscratch, sp
    addi sp, sp, -FRAME_SIZE
    sd a0, 0(sp)
    sd a1, 8(sp)
    sd a2, 16(sp)
    sd a3, 24(sp)
    sd a4, 32(sp)
    sd a5, 40(sp)
    sd a6, 48(sp)
    sd t0, 56(sp)
    sd a7, 64(sp)
    sd gp, 72(sp)
    sd tp, 80(sp)
    sd t1, 88(sp)
    sd t2, 96(sp)
    sd s0, 104(sp)
    sd s1, 112(sp)
    sd s2, 120(sp)
    sd s3, 128(sp)
    sd s4, 136(sp)
    sd s5, 144(sp)
    sd s6, 152(sp)
    sd s7, 160(sp)
    sd s8, 168(sp)
    sd s9, 176(sp)
    sd s10, 184(sp)
    sd t3, 192(sp)
    sd t4, 200(sp)
    sd t5, 208(sp)
    sd t6, 216(sp)
    sd s11, 224(sp)
    sd zero, 232(sp)
    sd ra, 240(sp)
    csrr t0, mscratch
    sd t0, 248(sp)
    csrr t0, mepc
    sd t0, 256(sp)
    csrr t0, mstatus
    sd t0, 264(sp)
    csrr t0, mcause
    sd t0, 272(sp)
    csrr t0, mtval
    sd t0, 280(sp)
    mv a0, sp
    ld a1, 272(sp)
    call q9a_rv64_dispatch
    j q9a_restore_frame

.globl q9a_enter_user
.type q9a_enter_user, @function
q9a_enter_user:
    lla t0, __stack_top
    csrw mscratch, t0
    j q9a_restore_frame

/* a0 names either the interrupted frame or the scheduler's selected frame. */
q9a_restore_frame:
    mv t5, a0
    ld t0, 256(t5)
    csrw mepc, t0
    ld t0, 264(t5)
    csrw mstatus, t0
    srli t1, t0, 11
    andi t1, t1, 3
    beqz t1, 1f
    /* Returning to M-mode: restore the interrupted kernel stack directly. */
    ld sp, 248(t5)
    lla t0, __stack_top
    csrw mscratch, t0
    j 2f
1:
    /* Returning to U-mode: restore its SP and keep the kernel top in mscratch. */
    ld t0, 248(t5)
    csrw mscratch, t0
    lla sp, __stack_top
    csrrw sp, mscratch, sp
2:
    ld a0, 0(t5)
    ld a1, 8(t5)
    ld a2, 16(t5)
    ld a3, 24(t5)
    ld a4, 32(t5)
    ld a5, 40(t5)
    ld a6, 48(t5)
    ld a7, 64(t5)
    ld gp, 72(t5)
    ld tp, 80(t5)
    ld t0, 56(t5)
    ld t1, 88(t5)
    ld t2, 96(t5)
    ld s0, 104(t5)
    ld s1, 112(t5)
    ld s2, 120(t5)
    ld s3, 128(t5)
    ld s4, 136(t5)
    ld s5, 144(t5)
    ld s6, 152(t5)
    ld s7, 160(t5)
    ld s8, 168(t5)
    ld s9, 176(t5)
    ld s10, 184(t5)
    ld t3, 192(t5)
    ld t4, 200(t5)
    ld t6, 216(t5)
    ld s11, 224(t5)
    ld ra, 240(t5)
    ld t5, 208(t5)
    mret

/* Kernel C ABI fibers: s0-s10 and ra are the twelve saved words. The kernel
   reserves s11 for the Q9 per-process data base and compiles with -ffixed-s11. */
.globl q9a_switch_fiber
.type q9a_switch_fiber, @function
q9a_switch_fiber:
    sd s0, 0(a0)
    sd s1, 8(a0)
    sd s2, 16(a0)
    sd s3, 24(a0)
    sd s4, 32(a0)
    sd s5, 40(a0)
    sd s6, 48(a0)
    sd s7, 56(a0)
    sd s8, 64(a0)
    sd s9, 72(a0)
    sd s10, 80(a0)
    sd ra, 88(a0)
    sd sp, 96(a0)
    ld s0, 0(a1)
    ld s1, 8(a1)
    ld s2, 16(a1)
    ld s3, 24(a1)
    ld s4, 32(a1)
    ld s5, 40(a1)
    ld s6, 48(a1)
    ld s7, 56(a1)
    ld s8, 64(a1)
    ld s9, 72(a1)
    ld s10, 80(a1)
    ld ra, 88(a1)
    ld sp, 96(a1)
    ld a0, 104(a1)
    ret
