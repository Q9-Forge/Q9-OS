#ifndef Q9_FDT_MEMORY_H
#define Q9_FDT_MEMORY_H
#include <stddef.h>
#include <stdint.h>
#define Q9_MEMORY_RANGES 64
struct q9_memory_range { uint64_t start,end; };
struct q9_memory_map { struct q9_memory_range range[Q9_MEMORY_RANGES]; unsigned count; uint64_t discovered; };
/* Parse without touching described RAM. Invalid/unsupported maps fail closed. */
int q9_memory_parse(const void *,size_t,struct q9_memory_map *);
int q9_memory_exclude(struct q9_memory_map *,uint64_t,uint64_t);
#endif
