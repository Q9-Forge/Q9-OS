/* Shared page-relocatable ARM64 kernel entry; boot environment arrives in x1. */
.section .text.boot, "ax"
.global _start
.type _start, %function
_start:
    mov x19, x1
    mov x20, x0
    msr daifset, #15
    /* Normalize an optional EL2 entry to EL1h for architecture-level kernel code. */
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
    adrp x1, __stack_top
    add x1, x1, :lo12:__stack_top
    mov sp, x1
    adrp x1, __bss_start
    add x1, x1, :lo12:__bss_start
    adrp x2, __bss_end
    add x2, x2, :lo12:__bss_end
2:
    cmp x1, x2
    b.hs 3f
    str xzr, [x1], #8
    b 2b
3:
    adrp x1, q9a_vectors
    add x1, x1, :lo12:q9a_vectors
    msr vbar_el1, x1
    isb
    mov x1, x19
    bl q9a_kernel_data_init
    mov x0, x20
    mov x1, x19
    bl q9a_main
4:
    wfe
    b 4b

/* Bootstrap private data before C can use the relocated GOT. */
.type q9a_kernel_data_init, %function
q9a_kernel_data_init:
    adrp x3, __data_load
    add x3, x3, :lo12:__data_load
    adrp x4, __data_start
    add x4, x4, :lo12:__data_start
    adrp x5, __data_end
    add x5, x5, :lo12:__data_end
    mov x6, x4
6:  cmp x6, x5
    b.hs 7f
    ldrb w7, [x3], #1
    strb w7, [x6], #1
    b 6b
7:  adrp x3, q9a_kernel_module
    add x3, x3, :lo12:q9a_kernel_module
    ldr x6, [x3, #0x58]
    movz x7, #0x4151
    movk x7, #0x4b39, lsl #16
    movk x7, #0x4943, lsl #32
    movk x7, #0x3150, lsl #48
    cmp x6, x7
    b.ne 10f
    ldr w6, [x3, #0x60]
    cmp w6, #486
    b.hi 10f
    add x7, x3, #0x68
    sub x5, x5, x4
8:  cbz w6, 9f
    ldr w8, [x7], #4
    tst x8, #7
    b.ne 10f
    add x9, x8, #8
    cmp x9, x5
    b.hi 10f
    ldr x9, [x4, x8]
    add x9, x9, x3
    str x9, [x4, x8]
    sub w6, w6, #1
    b 8b
9:  ret
10: wfe
    b 10b
