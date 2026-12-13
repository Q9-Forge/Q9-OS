/* x86 saved-register layout used by interrupt stubs and common services. */
#ifndef Q9_PORT_FRAME_H
#define Q9_PORT_FRAME_H
#include "q9k_trapframe.h"
#define Q9X_TF_SIZE 0x40U
_Static_assert(sizeof(Q9X_TrapFrame) == Q9X_TF_SIZE, "x86 frame size");
#endif
