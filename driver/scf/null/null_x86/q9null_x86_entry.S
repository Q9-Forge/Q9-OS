//-------------------------------------------------------------------------------------------------
// File:         q9null_x86_entry.S
//
// Description:  Assembler part of the x86 null SCF driver (module "nuldrv"): Q9 module header and
//               position-independent initialization of Q9_ScfDrvDispatch.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
//---------+-----+--------------------------------------------------------------------------+------

#define MOD_TYPE     0x0E           /* device driver (Q9_MT_DEVDRVR) */
#define MOD_LANG     0x01           /* machine code */
#define MOD_ATTR     0xA0           /* re-entrant, system state */
#define MOD_EDITION  1
#define DRV_DATA     64             /* static storage size (>= sizeof(Q9_ScfDrvDispatch)) */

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
    .long DRV_DATA                      /* 0x2C data */
    .long 1024                          /* 0x30 stack */
    .long 0, 0, 0, 0                    /* 0x34 idata, idref, init, term */
    .long 0, 0                          /* 0x44 dbias, cbias */
    .word 0                             /* 0x4C ident */
    .long 0, 0                          /* 0x4E spare */
    .word 0                             /* 0x56 parity (set by q9x86_modfix) */
mod_name:
    .asciz "nuldrv"
    .balign 4

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Populate Q9_ScfDrvDispatch at EBX using PC-relative runtime addresses.
// Parameter:    EBX                              drv_globals
// Return:       EAX - 0
//-------------------------------------------------------------------------------------------------
mod_entry:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    call 1f
1:
    popl %edx
    subl $(1b - mod_start), %edx
    movl $0x51395344, (%ebx)            /* Q9_SCFDRV_MAGIC */
    leal (fn_offsets - mod_start)(%edx), %esi
    leal 4(%ebx), %edi
    movl $5, %ecx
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

    .balign 4
fn_offsets:
    .long q9nullx_init  - mod_start
    .long q9nullx_term  - mod_start
    .long q9nullx_read  - mod_start
    .long q9nullx_write - mod_start
    .long q9nullx_ready - mod_start
