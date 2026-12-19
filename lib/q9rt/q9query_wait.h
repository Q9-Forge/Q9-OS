#pragma once
#include "q9rt.h"
#include "q9net.h"

/* The native port excludes the current tick, so Sleep(1) only yields.
 * Allow the resolver's 24-second retry window plus a final UDP exchange. */
static inline int q9_query_wait(unsigned state,unsigned polls)
{
    return state==Q9_PING_PENDING && polls<3499 && q9_sleep(2)>=0;
}
