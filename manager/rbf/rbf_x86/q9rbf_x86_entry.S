//-------------------------------------------------------------------------------------------------
// File:         q9rbf_x86_entry.S
//
// Description:  Assembler part of the x86 RBF file manager (module "rbf", file rbf32): Q9 module
//               header, position-independent Q9_FmDispatch setup, 16 file manager entry stubs and
//               block driver initialization call helper, kernel service call for the manager.
// Owner:        gud / afoe
// Version:      0.13
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
// 26-12-12| 0.11| q9rbfx_kcall: kernel services (Q$Time for OS-9000 time stamps)          | cla
// 26-12-13| 0.12| Module name rbf32 (the 68k file manager keeps rbf)                       | cla
// 26-12-13| 0.13| Module name rbf again (file stays rbf32): one name in every descriptor   | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rbf.h"

#define MOD_TYPE     0x0D           /* file manager (Q9_MT_FILEMAN) */
#define MOD_LANG     0x01           /* machine code */
#define MOD_ATTR     0xA0           /* re-entrant, system state */
#define MOD_EDITION  1
#define OG_SYSCALL   0xA8C          /* service entry for system state in the system globals */

    .section .text.q9head, "ax"
    .globl mod_start
    .hidden mod_start
mod_start:
    .word 0x4AFC                        /* 0x00 sync */
    .word 0x0002                        /* 0x02 sysrev */
    .long 0                             /* 0x04 size (set by q9x86_modfix) */
    .long 0                             /* 0x08 owner */
    .long mod_name - mod_start          /* 0x0C name */
    .word 0x0555                        /* 0x10 access */
    .word (MOD_TYPE << 8) | MOD_LANG    /* 0x12 type/language */
    .word (MOD_ATTR << 8) | 0           /* 0x14 attributes/revision */
    .word MOD_EDITION                   /* 0x16 edition */
    .long 0, 0, 0                       /* 0x18 needs, share (=0), symbol */
    .long mod_entry - mod_start         /* 0x24 exec */
    .long 0                             /* 0x28 excpt */
    .long Q9RBFX_STATE_SIZE             /* 0x2C data */
    .long 8192                          /* 0x30 stack */
    .long 0, 0, 0, 0                    /* 0x34 idata, idref, init, term */
    .long 0, 0                          /* 0x44 dbias, cbias */
    .word 0                             /* 0x4C ident */
    .long 0, 0                          /* 0x4E spare */
    .word 0                             /* 0x56 parity (set by q9x86_modfix) */
mod_name:
    .asciz "rbf"
    .balign 4

mod_entry:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    call 1f
1:
    popl %edx
    subl $(1b - mod_start), %edx
    movl $16, (%ebx)                    /* dispatch.count = Q9_FM_COUNT */
    leal (stub_offsets - mod_start)(%edx), %esi
    leal 4(%ebx), %edi
    movl $16, %ecx
2:
    movl (%esi), %eax
    addl %edx, %eax
    movl %eax, (%edi)
    addl $4, %esi
    addl $4, %edi
    decl %ecx
    jnz 2b
    xorl %eax, %eax
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

fm_common:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    pushl 8(%ebp)                       /* arg 4: Q9_PathCom * or Q9_DevList * */
    pushl %eax                          /* arg 3: parameter block */
    pushl %ecx                          /* arg 2: Q9_FM_* index */
    pushl %ebx                          /* arg 1: Q9RBFX_State * */
    call q9rbfx_dispatch
    addl $16, %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

.macro FM_STUB idx
fm_stub_\idx:
    movl $\idx, %ecx
    jmp fm_common
.endm

    FM_STUB 0
    FM_STUB 1
    FM_STUB 2
    FM_STUB 3
    FM_STUB 4
    FM_STUB 5
    FM_STUB 6
    FM_STUB 7
    FM_STUB 8
    FM_STUB 9
    FM_STUB 10
    FM_STUB 11
    FM_STUB 12
    FM_STUB 13
    FM_STUB 14
    FM_STUB 15

    .balign 4
stub_offsets:
    .long fm_stub_0  - mod_start
    .long fm_stub_1  - mod_start
    .long fm_stub_2  - mod_start
    .long fm_stub_3  - mod_start
    .long fm_stub_4  - mod_start
    .long fm_stub_5  - mod_start
    .long fm_stub_6  - mod_start
    .long fm_stub_7  - mod_start
    .long fm_stub_8  - mod_start
    .long fm_stub_9  - mod_start
    .long fm_stub_10 - mod_start
    .long fm_stub_11 - mod_start
    .long fm_stub_12 - mod_start
    .long fm_stub_13 - mod_start
    .long fm_stub_14 - mod_start
    .long fm_stub_15 - mod_start

    .globl q9rbfx_drv_initcall
    .hidden q9rbfx_drv_initcall
q9rbfx_drv_initcall:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %ecx
    pushl %edx
    pushl %esi
    pushl %edi
    movl 12(%ebp), %ebx
    call *8(%ebp)
    leal -20(%ebp), %esp
    popl %edi
    popl %esi
    popl %edx
    popl %ecx
    popl %ebx
    popl %ebp
    ret

    .globl q9rbfx_kcall
    .hidden q9rbfx_kcall
q9rbfx_kcall:
    pushl %ebx
    movl 8(%esp), %eax
    movl %fs:0, %ebx
    call *OG_SYSCALL(%ebx)
    popl %ebx
    ret
