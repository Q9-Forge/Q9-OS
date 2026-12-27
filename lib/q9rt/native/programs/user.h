#ifndef Q9A_USER_H
#define Q9A_USER_H
#include "../../../../kernel/native/abi.h"
#include <stddef.h>
struct result { int64_t value; uint64_t extra; };
#include "native_call.h"
static inline struct result call4(unsigned service, uint64_t a, uint64_t b, uint64_t c, uint64_t d)
{
    struct q9_native_result r = q9_native_call(service,a,b,c,d);
    return (struct result){r.value,r.extra};
}
#include "../../perr.h"
static inline struct result call3(unsigned service, uint64_t a, uint64_t b, uint64_t c)
{ return call4(service,a,b,c,0); }
static inline struct result call(unsigned service, uint64_t a, uint64_t b)
{ return call3(service,a,b,service == Q9A_I_CREATE ? Q9A_PERM_DEFAULT : 0); }
extern void q9a_signal_return(void) __attribute__((visibility("hidden")));
static inline struct result intercept(void (*handler)(uint32_t, uint32_t))
{ return call3(Q9A_ICPT, (uintptr_t)handler, 0, (uintptr_t)q9a_signal_return); }
struct wait_result { int64_t pid; uint64_t status, ticks; };
static inline struct wait_result wait_for(uint32_t child, uint32_t ticks)
{
    struct q9_native_result r = q9_native_call(Q9A_WAIT,child,ticks,0,0);
    return (struct wait_result){r.value,r.extra,r.remaining};
}
static inline struct result request_memory(uint32_t size, uint16_t color)
{ return call(Q9A_SRQMEM,size,color); }
static inline struct result return_memory(void *address, uint32_t size)
{ return call(Q9A_SRTMEM,(uintptr_t)address,size); }
static inline size_t length(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
static inline struct result fork_program_paths(const char *name, const char *args, unsigned int paths)
{
    struct q9a_fork_request request = {.mod_name=(uintptr_t)name, .params=(uintptr_t)args,
        .param_size=(uint32_t)length(args), .path_count=(uint16_t)paths};
    return call(Q9A_FORK, (uintptr_t)&request, 0);
}
/* Q$Chain shares fork's request layout and reports failures through parent wait. */
static inline __attribute__((noreturn)) void chain_program(const struct q9a_fork_request *request)
{
    (void)call(Q9A_CHAIN,(uintptr_t)request,0);
    __builtin_unreachable();
}
/* Existing diagnostics intentionally inherit their parent's auxiliary paths. */
static inline struct result fork_program(const char *name, const char *args)
{ return fork_program_paths(name,args,32); }
static inline void put(const char *s) { (void)call(Q9A_WRITE, (uintptr_t)s, length(s)); }
static inline int equal(const char *a, const char *b)
{ while (*a && *a == *b) { a++; b++; } return *a == *b; }
static inline void number(uint64_t value)
{
    char digits[24]; unsigned int i = sizeof(digits) - 1; digits[i] = 0;
    do { digits[--i] = (char)('0' + value % 10); value /= 10; } while (value);
    put(digits + i);
}
static inline void error_number(uint32_t value)
{
    uint32_t group=value>>16, code=value&0xffffU;
    if(group<100) put("0");
    if(group<10) put("0");
    number(group); put(":");
    if(code<100) put("0");
    if(code<10) put("0");
    number(code);
}
static inline uint64_t decimal(const char *s)
{
    uint64_t n = 0;
    while (*s >= '0' && *s <= '9') { if (n > 42949672) return UINT64_MAX; n = n * 10 + (unsigned int)(*s++ - '0'); }
    while (*s == ' ') s++;
    return *s ? UINT64_MAX : n;
}
#endif
