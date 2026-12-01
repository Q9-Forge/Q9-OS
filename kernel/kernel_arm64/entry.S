/* Q9 ARM64 bootstrap for QEMU virt, one CPU, MMU off. */
.section .text.boot, "ax"
.global _start
.type _start, %function
_start:
    msr daifset, #15
    /* QEMU may enter the kernel at EL2; use EL1h for kernel C code. */
    mrs x1, CurrentEL
    cmp x1, #8
    b.ne 1f
    mov x1, #(1 << 31)
    msr hcr_el2, x1
    mov x1, #3
    msr cnthctl_el2, x1
    msr cntvoff_el2, xzr
    adr x1, 1f
    msr elr_el2, x1
    mov x1, #0x3c5
    msr spsr_el2, x1
    eret
1:
    msr spsel, #1
    ldr x1, =__stack_top
    mov sp, x1
    ldr x1, =__bss_start
    ldr x2, =__bss_end
2:
    cmp x1, x2
    b.hs 3f
    str xzr, [x1], #8
    b 2b
3:
    ldr x1, =q9a_vectors
    msr vbar_el1, x1
    isb
    bl q9a_main
4:
    wfe
    b 4b
