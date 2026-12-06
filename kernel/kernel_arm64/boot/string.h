/* Freestanding FatFs uses the shared kernel_common memory primitives. */
#ifndef Q9K_PROVIDE_LIBC_STRING
#define Q9K_PROVIDE_LIBC_STRING
#endif
#include "../../kernel_common/q9k_string.h"
char *strchr(const char *,int);
