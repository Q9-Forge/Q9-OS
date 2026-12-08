//-------------------------------------------------------------------------------------------------
// File:         q9x86_frame.h
//
// Description:  Byte offsets of the register frame (Q9X_TrapFrame in q9x86_cpu.h) for assembler
//               sources; q9x86_cpu.h checks every offset against the structure.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_FRAME_H
#define Q9X86_FRAME_H

#define Q9X_TF_DS        0x00   // u16 segment registers
#define Q9X_TF_ES        0x02
#define Q9X_TF_FS        0x04
#define Q9X_TF_GS        0x06
#define Q9X_TF_EDI       0x08   // u32 general registers in PUSHA order
#define Q9X_TF_ESI       0x0C
#define Q9X_TF_EBP       0x10
#define Q9X_TF_CR0       0x14   // where PUSHA stores ESP; the stubs put CR0 there
#define Q9X_TF_EBX       0x18
#define Q9X_TF_EDX       0x1C
#define Q9X_TF_ECX       0x20
#define Q9X_TF_EAX       0x24
#define Q9X_TF_VECTOR    0x28   // u32 interrupt vector
#define Q9X_TF_EIP       0x2C   // u32 return address
#define Q9X_TF_CS        0x30   // u16 code segment
#define Q9X_TF_EFLAGS    0x34   // u32 flags
#define Q9X_TF_USER_ESP  0x38   // u32 stack pointer (only when coming from ring 3)
#define Q9X_TF_USER_SS   0x3C   // u16 stack segment (only when coming from ring 3)
#ifdef Q9_ARCH_XTENSA
#define Q9X_TF_SIZE      0x80
#else
#define Q9X_TF_SIZE      0x40   // size of the frame

#endif

#endif
