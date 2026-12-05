/* The sole public entry preserves the caller's data base and installs ours.
 * Drivers must never export direct pointers to private-state C functions. */
.section .text.start,"ax"
.global q9a_program_entry
q9a_program_entry:
    b 1f
    .long 0
    .quad 0x3156524439413951
    .quad 1
1:
    stp x28,x30,[sp,#-16]!
    mov x28,x0
    bl q9a_driver_dispatch
    ldp x28,x30,[sp],#16
    ret
