/* QEMU loads this small ELF, which starts the Q9 system module. */
.section .text.boot, "ax"
.global _boot
_boot:
    msr daifset, #15
#if Q9_BOOT_TIMING && defined(Q9A_SD_BOOT)
    mrs x9, cntpct_el0
#endif
#ifdef Q9A_BOARD_PI400
    mrs x1, mpidr_el1
    and x1, x1, #0xff
    cbz x1, 8f
9:  wfe
    b 9b
8:
#endif
    mrs x1, CurrentEL
#ifdef Q9A_BOARD_PI400
    cmp x1, #12
    b.ne 7f
    mov x1, #0x501
    msr scr_el3, x1
    adr x1, 7f
    msr elr_el3, x1
    mov x1, #0x3c9
    msr spsr_el3, x1
    eret
7:
    mrs x1, CurrentEL
#endif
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
    ldr x1, =__boot_bss_start
    ldr x2, =__boot_bss_end
4:  cmp x1, x2
    b.hs 5f
    str xzr, [x1], #8
    b 4b
5:
#if Q9_BOOT_TIMING && defined(Q9A_SD_BOOT)
    mov x1, x9
#endif
    bl q9boot_main
2:  wfe
    b 2b
