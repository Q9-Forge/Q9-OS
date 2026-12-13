#include "../../../../../lib/q9rt/native/programs/user.h"
static volatile uint64_t initialized=12345, zero;
static volatile uint64_t * volatile pointer=&initialized;
int q9a_program(const char *args, const struct q9a_fork_params *startup)
{
    (void)startup;
    if (initialized!=12345 || zero || pointer!=&initialized) return 90;
    initialized=54321;zero=1;
    if (equal(args,"sleep")) { call(Q9A_SLEEP,0,0); return 99; }
    if (equal(args,"delay")) call(Q9A_SLEEP,15,0);
#if Q9A_COMMAND == 25
    put("diskhello: ");
#else
    put("diskother: ");
#endif
    put(args); put("\r\n");return 0;
}
