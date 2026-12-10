/* Entry within the fixed-address kernel module, after the Q9 header padding. */
.section .text.kernel_entry, "ax"
.balign 4
.globl q9a_kernel_entry
.type q9a_kernel_entry, @function
q9a_kernel_entry:
    mv s0, a0
    mv s1, a1
    lla sp, __stack_top
    .option push
    .option norelax
    lla gp, __global_pointer$
    .option pop
    lla t0, __data_load
    lla t1, __data_start
    lla t2, __data_end
1:
    bgeu t1, t2, 2f
    lbu t3, 0(t0)
    sb t3, 0(t1)
    addi t0, t0, 1
    addi t1, t1, 1
    j 1b
2:
    lla t0, __bss_start
    lla t1, __bss_end
3:
    bgeu t0, t1, 4f
    sd zero, 0(t0)
    addi t0, t0, 8
    j 3b
4:
    mv a0, s0
    mv a1, s1
    call q9a_main
    call q9k64_halt
5:
    wfi
    j 5b
.size q9a_kernel_entry, .-q9a_kernel_entry
