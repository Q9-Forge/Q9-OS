.section .text.start,"ax"
.global q9a_program_entry
q9a_program_entry:
    .byte 0xeb,0x16,0x90,0x90
    .long 0
    .quad 0x3156524439413951,1
    jmp q9a_driver_dispatch
