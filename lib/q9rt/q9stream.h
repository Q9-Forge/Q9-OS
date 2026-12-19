#pragma once
#include "q9query.h"

/* Calls wait for netd to service the mailbox, never for a remote packet.
 * A positive open result is a process-local handle, not a path number.
 * Retry -Q9_ERR_EAGAIN. Transfer calls may return a short count. */
static inline int q9_conn_call(unsigned op,uint32_t arg,uint16_t port,void *data,unsigned len)
{
    int n=q9_query(op,&arg,port,data,len,op==Q9_CONN_RECV?port:len);
    if(n<0) return n;
    if(op==Q9_CONN_RECV && (int32_t)arg>=0 && arg!=(uint32_t)n) return -Q9_ERR_NOTRDY;
    return (int32_t)arg;
}
static inline int q9_conn_open(uint32_t address,uint16_t port)
{ return q9_conn_call(Q9_CONN_OPEN,address,port,NULL,0); }
/* 0 connecting, 1 connected, negative on error. */
static inline int q9_conn_status(int h)
{ return q9_conn_call(Q9_CONN_STATUS,h,0,NULL,0); }
static inline int q9_conn_send(int h,const void *p,unsigned n)
{ return q9_conn_call(Q9_CONN_SEND,h,0,(void *)p,n>Q9_NET_CAP?Q9_NET_CAP:n); }
/* A zero count with nonzero capacity means peer EOF. */
static inline int q9_conn_recv(int h,void *p,unsigned n)
{ return n?q9_conn_call(Q9_CONN_RECV,h,n>Q9_NET_CAP?Q9_NET_CAP:n,p,0):0; }
static inline int q9_conn_shutdown(int h)
{ return q9_conn_call(Q9_CONN_SHUT,h,0,NULL,0); }
static inline int q9_conn_release(int h)
{ return q9_conn_call(Q9_CONN_RELEASE,h,0,NULL,0); }
