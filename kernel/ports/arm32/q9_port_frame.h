#pragma once
/* SYS-mode register bank followed by the SRS/RFE return pair. */
#define Q9_PORT_EXTRA_REGISTERS uint32_t r[13], lr, pc, cpsr;
#include "q9k_trapframe.h"
#undef Q9_PORT_EXTRA_REGISTERS
#define Q9X_TF_SIZE 128U
_Static_assert(sizeof(Q9X_TrapFrame) == Q9X_TF_SIZE, "ARM frame size");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, r) == 64, "ARM register bank");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, pc) == 120, "SRS return pair");
