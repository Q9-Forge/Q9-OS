#ifndef Q9_ALIAS_H
#define Q9_ALIAS_H
#include <stdint.h>
// Element of the alias list; source and target strings follow the element.
typedef struct Q9_AliasList {
    uint32_t size;                      // size of the element with its strings
    struct Q9_AliasList *prev;
    struct Q9_AliasList *next;
    uint16_t source_count;              // number of elements in the source string
    uint16_t source_size;               // size of the source (alias) string
    uint16_t target_size;               // size of the target string
} Q9_AliasList;

#endif
