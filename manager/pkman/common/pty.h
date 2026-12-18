#pragma once
#include <stdint.h>

/* A single producer and consumer per direction. The parameter-block
 * binding serializes each operation on one core. */
/* Initial terminal geometry until remote resize is negotiated. */
#define Q9_PTY_GRID ((24U<<16)|80U)
#define Q9_PTY_CAP 4096U
struct q9_pty_ring { unsigned first,used;uint8_t bytes[Q9_PTY_CAP]; };
struct q9_pty {
    struct q9_pty_ring input,output;
    unsigned master,slave,hung_up;
};
_Static_assert(sizeof(struct q9_pty)<=8224,"PTY unit storage");
static inline int pty_put(struct q9_pty_ring *q,uint8_t c)
{
    if(q->used==Q9_PTY_CAP) return 0;
    q->bytes[(q->first+q->used)%Q9_PTY_CAP]=c;
    q->used++;
    return 1;
}
static inline int pty_take(struct q9_pty_ring *q)
{
    if(!q->used) return -1;
    int c=q->bytes[q->first];
    q->first=(q->first+1)%Q9_PTY_CAP;
    q->used--;
    return c;
}
