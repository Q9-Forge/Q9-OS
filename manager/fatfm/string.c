/* Additional freestanding helper required by FatFs. */
#include <stddef.h>
char *strchr(const char *s,int value)
{
    do { if(*s==(char)value) return (char *)s; } while(*s++);
    return NULL;
}
