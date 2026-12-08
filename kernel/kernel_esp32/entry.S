.section .iram.boot,"ax"
.balign 4
.global _start
_start:
    rsil a0,15
    movi a0,0
    wsr a0,intenable
    wsr a0,windowbase
    movi a0,1
    wsr a0,windowstart
    movi a0,0x4000f
    wsr a0,ps
    rsync
    movi a1,__boot_stack_top
    call8 q9e_boot
.section .text.q9e_enter,"ax"
.balign 4
.global q9e_enter
q9e_enter:
    movi a0,15
    wsr a0,ps
    movi a0,0
    wsr a0,windowbase
    movi a0,0
    wsr a0,cpenable
    movi a0,1
    wsr a0,windowstart
    rsync
    movi a1,__boot_stack_top
    movi a2,__kernel_iram_start
    movi a3,__kernel_iram_end
    movi a4,__kernel_iram_load
6:  bgeu a2,a3,7f
    l32i a5,a4,0
    s32i a5,a2,0
    addi a2,a2,4
    addi a4,a4,4
    j 6b
7:  memw
    isync
    movi a2,__data_start
    movi a3,__data_end
    movi a4,__data_load
1:  bgeu a2,a3,2f
    l32i a5,a4,0
    s32i a5,a2,0
    addi a2,a2,4
    addi a4,a4,4
    j 1b
2:  movi a2,__bss_start
    movi a3,__bss_end
    movi a4,0
3:  bgeu a2,a3,4f
    s32i a4,a2,0
    addi a2,a2,4
    j 3b
4:  movi a2,0x51394231
    movi a3,0x3ffdc000
    movi a0,Q9E_BootKernel
    callx0 a0
5:  j 5b

.section .iram.vectors,"ax"
.balign 1024
.global q9e_vectors
q9e_vectors:
.rept 12
    j q9e_stop
    .balign 64
.endr
.org 0x300
    j q9e_exception
.org 0x340
    j q9e_exception
.org 0x380
    j q9e_stop
.org 0x3c0
    j q9e_stop
.org 0x400
q9e_stop:
    rsil a0,15
1:  j 1b

/* The leading 64 bytes are Q9's existing 32-bit service register record.
 * a2..a8 correspond to eax,ebx,ecx,edx,esi,edi,ebp; the rest follow it. */
.section .iram.context,"ax"
.balign 4
q9e_exception:
    wsr a0,excsave1
    wsr a1,misc1
    wsr a2,misc0
    movi a0,q9e_mode
    l32i a0,a0,0
    beqz a0,1f
    movi a1,q9e_kernel_stack
    l32i a1,a1,0
1:  addi a1,a1,-128
    s32i a3,a1,24
    s32i a4,a1,32
    s32i a5,a1,28
    s32i a6,a1,12
    s32i a7,a1,8
    s32i a8,a1,16
    s32i a9,a1,68
    s32i a10,a1,72
    s32i a11,a1,76
    s32i a12,a1,80
    s32i a13,a1,84
    s32i a14,a1,88
    s32i a15,a1,92
    s32i a0,a1,48
    movi a2,q9e_mode
    movi a0,0
    s32i a0,a2,0
    rsr a2,excsave1
    s32i a2,a1,64
    rsr a2,misc0
    s32i a2,a1,36
    rsr a2,misc1
    s32i a2,a1,56
    s32i a2,a1,20
    rsr a2,epc1
    s32i a2,a1,44
    rsr a2,ps
    s32i a2,a1,112
    movi a2,0x202
    s32i a2,a1,52
    rsr a2,sar
    s32i a2,a1,96
    rsr a2,lbeg
    s32i a2,a1,100
    rsr a2,lend
    s32i a2,a1,104
    rsr a2,lcount
    s32i a2,a1,108
    rur a2,threadptr
    s32i a2,a1,116
    movi a2,15
    wsr a2,ps
    rsync
    mov a2,a1
    movi a0,Q9E_Dispatch
    callx0 a0
    mov a1,a2
    l32i a2,a1,48
    extui a2,a2,0,2
    movi a0,q9e_mode
    s32i a2,a0,0
    l32i a2,a1,44
    wsr a2,epc1
    l32i a2,a1,112
    wsr a2,ps
    l32i a2,a1,96
    wsr a2,sar
    l32i a2,a1,100
    wsr a2,lbeg
    l32i a2,a1,104
    wsr a2,lend
    l32i a2,a1,108
    wsr a2,lcount
    l32i a2,a1,116
    wur a2,threadptr
    l32i a0,a1,64
    l32i a2,a1,36
    l32i a3,a1,24
    l32i a4,a1,32
    l32i a5,a1,28
    l32i a6,a1,12
    l32i a7,a1,8
    l32i a8,a1,16
    l32i a9,a1,68
    l32i a10,a1,72
    l32i a11,a1,76
    l32i a12,a1,80
    l32i a13,a1,84
    l32i a14,a1,88
    l32i a15,a1,92
    l32i a1,a1,56
    rsync
    rfe

.text
.balign 4
.global Q9X_SysCallEntry
Q9X_SysCallEntry:
    j Q9E_SystemCall
.balign 4
.global Q9X_TaskExitStub
Q9X_TaskExitStub:
    call0 Q9X_TaskExitCurrent
    movi a3,0x81
    syscall
1:  j 1b

.balign 4
.global Q9X_HookNop
Q9X_HookNop:
    movi a2,0
    ret
.balign 4
.global Q9X_HookUnknown
Q9X_HookUnknown:
    movi a2,0xd0
    ret
