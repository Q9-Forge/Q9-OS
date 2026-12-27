/* Native-style request vocabulary over the 32-bit parameter-block runtime. */
#ifndef Q9A_USER_H
#define Q9A_USER_H
#include "abi.h"
#include <string.h>
struct result { int64_t value; uint64_t extra; };
extern struct result q9_program_service(unsigned, uint64_t, uint64_t, uint64_t, uint64_t);
static inline struct result call4(unsigned op,uint64_t a,uint64_t b,uint64_t c,uint64_t d)
{ return q9_program_service(op,a,b,c,d); }
#include "../../perr.h"
static inline struct result call3(unsigned op,uint64_t a,uint64_t b,uint64_t c)
{ return call4(op,a,b,c,0); }
static inline struct result call(unsigned op,uint64_t a,uint64_t b)
{ return call4(op,a,b,0,0); }
static inline void put(const char *text)
{ call3(Q9A_I_WRITE,1,(uintptr_t)text,strlen(text)); }
static inline void number(uint32_t value)
{
    char buf[12],*p=buf+11;
    *p=0;
    do { *--p='0'+value%10;value/=10; } while(value);
    put(p);
}
#endif
