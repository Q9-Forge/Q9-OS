#pragma once
#include <netdb.h>
/* The tools entry trampoline reserves a12 for this process's data area.
 * No writable static objects are allowed in a flash-mapped module. */
struct q9_bsd_state {
    int error;
    char dotted[16],name[254],*addresses[2],*aliases[1];
    struct in_addr ip;
    struct hostent host;
};
_Static_assert(sizeof(struct q9_bsd_state)<=384,"BSD process storage");
static inline struct q9_bsd_state *q9_bsd_state(void)
{
    struct q9_bsd_state *state;
    __asm__("mov %0,a12":"=a"(state));
    return state;
}
