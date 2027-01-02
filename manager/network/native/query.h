#pragma once
#include "q9query_wait.h"
#include "../common/socket.h"

static inline int native_net_query(int fd,struct q9_net_job *job)
{
    /* One query at a time: let another program finish its own. */
    enum { BUSY_POLLS=500 };
    int n;
    for(unsigned i=0;(n=q9_write(fd,job,sizeof *job))==-Q9_ERR_EVBUSY && i<BUSY_POLLS;i++)
        if(q9_sleep(2)<0) break;
    if(n!=sizeof *job) return n<0?-n:Q9_ERR_NOTRDY;
    for(unsigned i=0;;i++) {
        n=q9_read(fd,job,sizeof *job);
        if(n!=sizeof *job) return n<0?-n:Q9_ERR_NOTRDY;
        if(job->owner==Q9_PING_DONE) return 0;
        if(!q9_query_wait(job->owner,i)) break;
    }
    return Q9_ERR_NOTRDY;
}
