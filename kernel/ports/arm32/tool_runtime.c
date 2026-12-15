#include "runtime_headers.h"
#include "paramblock_backend.h"

static struct q9_runtime_state *runtime_state(void)
{
    struct q9_runtime_state *s;
    __asm__("mov %0,r9" : "=r"(s));
    return s;
}
#include "runtime.c"
