#pragma once
#include "q9rt.h"

/* Fork with exactly the three standard paths on one SCF endpoint.
 * Keep the controller, listener and any other session private to the parent. */
static inline int q9_pty_program(unsigned unit,int *pid,const char *name,const char *args)
{
    if(unit>1) return -Q9_ERR_PARAM;
#ifdef Q9_NATIVE_SSH
    char master[]="/pty/0",slave[]="/tty0";
#else
    char master[]="/pty0",slave[]="/tty0";
#endif
    master[sizeof master-2]+=unit;slave[4]+=unit;
    int m=q9_open(master,Q9_UPDATE);
    if(m<0) return m;
    int t=q9_open(slave,Q9_UPDATE);
    if(t<0) { q9_close(m);return t; }
    int saved[3],rc=-Q9_ERR_PTHFUL;
    unsigned count=0;
    for(;count<3;count++) {
        saved[count]=q9_dup(count);
        if(saved[count]<0) goto restore;
        q9_close(count);
        if(q9_dup(t)!=(int)count) { count++;goto restore; }
    }
    rc=q9_fork_load(name,args,q9_strlen(args)+1,3);
restore:
    for(unsigned i=0;i<count;i++) {
        q9_close(i);
        q9_dup(saved[i]);
        q9_close(saved[i]);
    }
    q9_close(t);
    if(rc<0) { q9_close(m);return rc; }
    *pid=rc;
    return m;
}

static inline int q9_pty_shell(unsigned unit,int *pid)
{
    return q9_pty_program(unit,pid,"q9sh","");
}
