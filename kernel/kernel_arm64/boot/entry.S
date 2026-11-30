/* QEMU loads this small ELF, which starts the Q9 system module. */
.section .text.boot, "ax"
.global _boot
_boot:
    msr daifset, #15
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
    ldr x1, =__boot_stack_top
    mov sp, x1
    bl q9boot_main
2:  wfe
    b 2b
