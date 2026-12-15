/* Firmware and the RAM updater enter at 0x8000 with caches disabled. */
.syntax unified
.arm
.section .text.boot,"ax"
.global _start
_start:
    cpsid if, #0x1f
    ldr sp, =__stack_top
    ldr r0, =__bss_start
    ldr r1, =__bss_end
    mov r2, #0
1:  cmp r0, r1
    strlo r2, [r0], #4
    blo 1b
    bl sd_boot
2:  b 2b
.section .rodata.recovery,"a"
.balign 4
.global recovery, recovery_end
recovery:
    .incbin "kernel.mod"
    .incbin "bootmods"
recovery_end:
