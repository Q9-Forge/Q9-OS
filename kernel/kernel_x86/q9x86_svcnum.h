/* Q9's 32-bit service ABI is shared; this gate number is x86-specific. */
#include "../kernel_common/q9x86_svcnum.h"
#ifndef Q9X_SVC_VECTOR
#define Q9X_SVC_VECTOR 0xFF
#endif
