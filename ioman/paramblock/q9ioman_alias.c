/* Parameter-block adapter for the shared IOMan alias table. */
#include "q9ioman.h"
#include "../core/aliases.h"

static void *allocate_alias(size_t n) { return q9iox_alloc(n); }
static void release_alias(void *p,size_t n) { q9iox_free(p,n); }

uint32_t q9iox_alias_define(Q9IOX_State *st,const char *name,const char *target)
{
    return alias_define(&st->aliases,name,target,allocate_alias,release_alias);
}

void q9iox_alias_read(Q9IOX_State *st,uint8_t *buffer,uint32_t *count)
{
    *count=alias_read(st->aliases,buffer,*count);
}

uint32_t q9iox_alias_resolve(Q9IOX_State *st,const char *name,char **resolved)
{
    *resolved=0;
    if(!alias_lookup(st->aliases,name)) return 0;
    char path[256];
    unsigned error=alias_expand(st->aliases,name,path);
    if(error) return error;
    unsigned size=q9iox_strlen(path)+1;
    *resolved=q9iox_alloc(size);
    if(!*resolved) return Q9_ERR_MEMFUL;
    memcpy(*resolved,path,size);
    return 0;
}
