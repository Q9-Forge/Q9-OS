/* Report assertions from upstream C sources through the Q9 test console. */
#include "q9rt.h"

void __assert_func(const char *file, int line, const char *function, const char *condition)
{
    (void)function;
    q9_puts(1, file);
    q9_puts(1, " line ");
    q9_putu32(1, line);
    q9_puts(1, ": ");
    q9_putln(1, condition);
    q9_exit(1);
}
