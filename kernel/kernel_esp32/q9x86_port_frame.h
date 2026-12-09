/* Xtensa saved-register layout: shared Q9 frame prefix plus CPU restore state. */
#ifndef Q9X86_PORT_FRAME_H
#define Q9X86_PORT_FRAME_H
#include <stdint.h>
#include "../kernel_common/q9x86_frame.h"

typedef struct Q9X_TrapFrame {
    uint16_t ds, es, fs, gs;
    uint32_t edi, esi, ebp, cr0, ebx, edx, ecx, eax;
    uint32_t vector;
    uint32_t eip;
    uint16_t cs, reserved1;
    uint32_t eflags;
    uint32_t user_esp;
    uint16_t user_ss, reserved2;
    uint32_t a0, a9, a10, a11, a12, a13, a14, a15;
    uint32_t sar, lbeg, lend, lcount, ps, threadptr, reserved_xtensa[2];
} Q9X_TrapFrame;

_Static_assert(__builtin_offsetof(Q9X_TrapFrame, ds) == Q9X_TF_DS, "frame ds");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, gs) == Q9X_TF_GS, "frame gs");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, edi) == Q9X_TF_EDI, "frame edi");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, esi) == Q9X_TF_ESI, "frame esi");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, ebp) == Q9X_TF_EBP, "frame ebp");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, cr0) == Q9X_TF_CR0, "frame cr0");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, ebx) == Q9X_TF_EBX, "frame ebx");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, edx) == Q9X_TF_EDX, "frame edx");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, ecx) == Q9X_TF_ECX, "frame ecx");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, eax) == Q9X_TF_EAX, "frame eax");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, vector) == Q9X_TF_VECTOR, "frame vector");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, eip) == Q9X_TF_EIP, "frame eip");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, cs) == Q9X_TF_CS, "frame cs");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, eflags) == Q9X_TF_EFLAGS, "frame eflags");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, user_esp) == Q9X_TF_USER_ESP, "frame user_esp");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, user_ss) == Q9X_TF_USER_SS, "frame user_ss");
#define Q9X_TF_SIZE 0x80U
_Static_assert(sizeof(Q9X_TrapFrame) == Q9X_TF_SIZE, "Xtensa frame size");
#endif
