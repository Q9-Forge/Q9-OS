/* Preserve call0 callee-saved registers across a windowed ROM call. Reserve
 * the window spill area and temporarily use ROM's window exception vectors. */
.section .iram.context,"ax"
.balign 4
.global Q9E_FlashRom
Q9E_FlashRom:
    addi a1,a1,-96
    s32i a0,a1,32
    s32i a12,a1,36
    s32i a13,a1,40
    s32i a14,a1,44
    s32i a15,a1,48
    rsil a4,15
    s32i a4,a1,52
    rsr a4,vecbase
    s32i a4,a1,56
    movi a4,0x40000000
    wsr a4,vecbase
    movi a4,0x4000f
    wsr a4,ps
    rsync
    mov a10,a2
    mov a11,a3
    call8 q9e_flash_rom
    mov a2,a10
    l32i a4,a1,56
    wsr a4,vecbase
    l32i a4,a1,52
    wsr a4,ps
    rsync
    l32i a0,a1,32
    l32i a12,a1,36
    l32i a13,a1,40
    l32i a14,a1,44
    l32i a15,a1,48
    addi a1,a1,96
    ret
