#include <stdint.h>
#include "q9k_string.h"
void *memmove(void *dst,const void *src,size_t n)
{
    unsigned char *d=dst;const unsigned char *s=src;
    if((uintptr_t)d<(uintptr_t)s) while(n--) *d++=*s++;
    else while(n) { n--;d[n]=s[n]; }
    return dst;
}
