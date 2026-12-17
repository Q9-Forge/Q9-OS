#pragma once
#include "types.h"
#define FD_SETSIZE 64
typedef struct { uint32_t bits[2]; } fd_set;
struct timeval { long tv_sec,tv_usec; };
static inline void FD_ZERO(fd_set *s) { s->bits[0]=s->bits[1]=0; }
static inline void FD_SET(int fd,fd_set *s)
{ if((unsigned)fd<FD_SETSIZE) s->bits[fd/32]|=1U<<(fd%32); }
static inline void FD_CLR(int fd,fd_set *s)
{ if((unsigned)fd<FD_SETSIZE) s->bits[fd/32]&=~(1U<<(fd%32)); }
static inline int FD_ISSET(int fd,const fd_set *s)
{ return (unsigned)fd<FD_SETSIZE && (s->bits[fd/32]&(1U<<(fd%32))); }
int select(int,fd_set *,fd_set *,fd_set *,struct timeval *);
