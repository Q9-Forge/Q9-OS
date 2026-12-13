#include <stddef.h>
#include <stdint.h>
#include "abi.h"
struct result { int64_t value; uint64_t extra; };
struct result call4(unsigned,uint64_t,uint64_t,uint64_t,uint64_t);
static inline struct result call3(unsigned op,uint64_t a,uint64_t b,uint64_t c) { return call4(op,a,b,c,0); }
static inline struct result call(unsigned op,uint64_t a,uint64_t b) { return call4(op,a,b,0,0); }
static inline size_t length(const char *s) { size_t n=0;while(s[n]) n++;return n; }
static inline int equal(const char *a,const char *b) { while(*a && *a==*b) {a++;b++;}return *a==*b; }
static inline struct result request_memory(uint32_t n,uint16_t color) { return call(Q9A_SRQMEM,n,color); }
static inline struct result return_memory(void *p,uint32_t n) { return call(Q9A_SRTMEM,(uintptr_t)p,n); }
void put(const char *);
/* The host installer has no signal trampoline. */
static inline struct result intercept(void (*handler)(uint32_t, uint32_t))
{ return call3(Q9A_ICPT,(uintptr_t)handler,0,0); }
