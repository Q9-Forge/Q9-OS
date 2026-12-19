#pragma once
#include "q9rt.h"
int q9_seed(unsigned char *dst,unsigned n)
{
    static unsigned char io[64];
    /* Require an OS entropy device. No clock, MAC or constant fallback. */
    int fd=q9_open("/rng",Q9_READ);
    if(fd<0) return -1;
#ifdef Q9_NATIVE_SSH
    int rc=n>sizeof io?-1:q9_read(fd,io,n);
#else
    char raw[32]={0};
    /* Library allocations can be outside the initial user data block. */
    int rc=n>sizeof io || q9_setopt(fd,raw)?-1:q9_read(fd,io,n);
#endif
    if(rc==(int)n) memcpy(dst,io,n);
    memset(io,0,sizeof io);
    return q9_close(fd) || rc!=(int)n ? -1:0;
}
static int require(const char *name,const char *file,unsigned type,const void **head)
{
    int rc=q9_link(name,type,head);
    if(rc==-Q9_ERR_MNF) rc=q9_load_module(file,Q9_READ,head);
    return rc;
}
