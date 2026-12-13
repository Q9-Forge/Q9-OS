/* Xtensa saved-register layout: shared Q9 frame prefix plus CPU restore state. */
#ifndef Q9_PORT_FRAME_H
#define Q9_PORT_FRAME_H
#define Q9_PORT_EXTRA_REGISTERS \
    uint32_t a0, a9, a10, a11, a12, a13, a14, a15; \
    uint32_t sar, lbeg, lend, lcount, ps, threadptr, reserved_xtensa[2];
#include "q9k_trapframe.h"
#undef Q9_PORT_EXTRA_REGISTERS
#define Q9X_TF_SIZE 0x80U
_Static_assert(sizeof(Q9X_TrapFrame) == Q9X_TF_SIZE, "Xtensa frame size");
#endif
