/* QEMU virt direct boot enters in M-mode: a0=hart ID, a1=FDT pointer. */
.section .text.boot, "ax"
.globl _start
.type _start, @function
_start:
    mv s0, a0
    mv s1, a1
    la sp, __boot_stack_top
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    la t0, __bss_start
    la t1, __bss_end
1:
    bgeu t0, t1, 2f
    sd zero, 0(t0)
    addi t0, t0, 8
    j 1b
2:
    mv a0, s0
    mv a1, s1
    call q9r_boot_main
3:
    wfi
    j 3b
.size _start, .-_start

.section .bss.stack, "aw", @nobits
.balign 16
.space 16384
.globl __boot_stack_top
__boot_stack_top:
