#pragma once
#include "peer_reply.h"
static enum mode mode;
static uint8_t pending[512];
static unsigned size;
static int64_t simulated_peer(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    (void)ctx;
    uint8_t *f=(void *)a,*r=pending;
    if(op==Q9D_READ) {
        unsigned len=size;
        PEER_CHECK(len<=n);
        memcpy(f,r,len);
        size=0;
        return len;
    }
    PEER_CHECK(op==Q9D_WRITE && n>=34 && n<=sizeof pending && !size);
    if(mode==SILENT) return 0;
    if(peer_reply(mode,f,n,r)) return -1;
    size=n;
    return 0;
}
