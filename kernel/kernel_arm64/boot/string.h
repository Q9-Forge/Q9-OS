/* Freestanding FatFs uses the same memory primitives as the kernel. */
#include "../../kernel_x86/q9x86_string.h"
char *strchr(const char *,int);
