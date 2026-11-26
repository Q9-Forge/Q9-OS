//-------------------------------------------------------------------------------------------------
// File:         q9ioman_x86_alias.c
//
// Description:  x86 I/O manager: the alias list (Q$Alias, Q$RdAlst) and the resolution of aliases
//               in path names. The list is system-wide and lives in system memory; an alias
//               stands for the first element of an absolute path name ("/xx/file" with "/xx" for
//               "/t1" becomes "/t1/file"). Behavior as observed with the existing I/O manager
//               (test module q9ioal and the "alias" command): names compare without regard to
//               case, a new alias goes to the end of the list, defining an alias again replaces
//               its target in place, a target of 0 deletes it, and aliases of aliases resolve.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version                                                          | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9ioman_x86.h"

#define ERR_OK      0U
#define ERR_MEMFUL  0xCFU       // no memory
#define ERR_BPNAM   0xD7U       // bad path name (also: no such alias)
#define MAX_DEPTH   8U          // aliases resolved for one name at most (guards against loops)

//-------------------------------------------------------------------------------------------------
// Function:     source_of / target_of
// Description:  The strings that follow an alias list element: the alias name (first element of
//               a path, without '/') and the path list it stands for, both NUL-terminated.
// Parameter:    Q9_AliasList *e                  element
// Return:       char *                           string
//-------------------------------------------------------------------------------------------------
static char *source_of(Q9_AliasList *e)
{
    return (char *)(e + 1);
}

static char *target_of(Q9_AliasList *e)
{
    return source_of(e) + e->source_size;
}

//-------------------------------------------------------------------------------------------------
// Function:     lower
// Description:  ASCII lower case of a character.
// Parameter:    char c                           character
// Return:       char                             lower case character
//-------------------------------------------------------------------------------------------------
static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

//-------------------------------------------------------------------------------------------------
// Function:     find
// Description:  Element whose alias name equals a name element, without regard to case.
// Parameter:    Q9IOX_State *st                  state
//               const char *name                 name element (not terminated)
//               uint32_t len                     its length
// Return:       Q9_AliasList *                   element, or 0
//-------------------------------------------------------------------------------------------------
static Q9_AliasList *find(Q9IOX_State *st, const char *name, uint32_t len)
{
    Q9_AliasList *e;
    uint32_t i;

    for (e = st->aliases; e != 0; e = e->next) {
        const char *s = source_of(e);

        if (e->source_size != len + 1U)
            continue;
        for (i = 0U; i < len && lower(s[i]) == lower(name[i]); ++i)
            ;
        if (i == len)
            return e;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     element
// Description:  First element of a name after one leading '/' (up to the next '/' or the end).
// Parameter:    const char *name                 name
//               uint32_t *len                    receives the length of the element
// Return:       const char *                     start of the element
//-------------------------------------------------------------------------------------------------
static const char *element(const char *name, uint32_t *len)
{
    uint32_t n = 0U;

    if (name[0] == Q9_PATH_DELIM)
        ++name;
    while (name[n] != '\0' && name[n] != Q9_PATH_DELIM)
        ++n;
    *len = n;
    return name;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_alias_define
// Description:  Q$Alias: define an alias for a path list, replace the path list of an alias
//               that exists (same place in the list), or delete the alias (real = 0).
// Parameter:    Q9IOX_State *st                  state
//               const char *alias                alias name ("/xx" or "xx")
//               const char *real                 path list it stands for, 0 = delete
// Return:       uint32_t                         error number (ERR_BPNAM: empty name, or no such
//                                                alias to delete)
//-------------------------------------------------------------------------------------------------
uint32_t q9iox_alias_define(Q9IOX_State *st, const char *alias, const char *real)
{
    Q9_AliasList *old, *e;
    const char *name;
    uint32_t len, tlen, size;

    if (alias == 0)
        return ERR_BPNAM;
    name = element(alias, &len);
    if (len == 0U)
        return ERR_BPNAM;
    old = find(st, name, len);
    if (real == 0) {
        if (old == 0)
            return ERR_BPNAM;
        e = 0;
    } else {
        tlen = q9iox_strlen(real);
        size = (uint32_t)sizeof(Q9_AliasList) + len + 1U + tlen + 1U;
        e = q9iox_alloc(size);
        if (e == 0)
            return ERR_MEMFUL;
        e->size = size;
        e->source_count = 1U;
        e->source_size = (uint16_t)(len + 1U);
        e->target_size = (uint16_t)(tlen + 1U);
        memcpy(source_of(e), name, len);
        source_of(e)[len] = '\0';
        memcpy(target_of(e), real, tlen + 1U);
    }
    if (old != 0) {
        // replace (or remove) the old element at its place
        if (e != 0) {
            e->prev = old->prev;
            e->next = old->next;
        }
        if (old->prev != 0)
            old->prev->next = e != 0 ? e : old->next;
        else
            st->aliases = e != 0 ? e : old->next;
        if (old->next != 0)
            old->next->prev = e != 0 ? e : old->prev;
        q9iox_free(old, old->size);
        return ERR_OK;
    }
    // append a new element
    if (st->aliases == 0) {
        st->aliases = e;
    } else {
        Q9_AliasList *last = st->aliases;

        while (last->next != 0)
            last = last->next;
        last->next = e;
        e->prev = last;
    }
    return ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_alias_read
// Description:  Q$RdAlst: copy the alias list into a buffer, every element as "name\0target\0",
//               from the start of the list and only whole elements. The count becomes the size of
//               the whole list, at most the size of the buffer.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *buffer                  buffer
//               uint32_t *count                  in: size of the buffer; out: as described
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
void q9iox_alias_read(Q9IOX_State *st, uint8_t *buffer, uint32_t *count)
{
    Q9_AliasList *e;
    uint32_t used = 0U, total = 0U;
    int full = 0;

    for (e = st->aliases; e != 0; e = e->next) {
        uint32_t n = (uint32_t)e->source_size + e->target_size;

        total += n;
        if (full || used + n > *count) {
            full = 1;
            continue;
        }
        memcpy(buffer + used, source_of(e), e->source_size);
        memcpy(buffer + used + e->source_size, target_of(e), e->target_size);
        used += n;
    }
    if (total < *count)
        *count = total;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_alias_resolve
// Description:  Replace the first element of an absolute path name by the path list of its alias,
//               again for the result (aliases of aliases), at most MAX_DEPTH times.
// Parameter:    Q9IOX_State *st                  state
//               const char *name                 path name
//               char **resolved                  receives the new name in system memory (free it
//                                                with q9iox_free, size = length + 1), or 0 when
//                                                no alias applies
// Return:       uint32_t                         error number (ERR_BPNAM: too many aliases)
//-------------------------------------------------------------------------------------------------
uint32_t q9iox_alias_resolve(Q9IOX_State *st, const char *name, char **resolved)
{
    const char *cur = name;
    char *buf = 0;
    uint32_t depth;

    *resolved = 0;
    for (depth = 0U; depth <= MAX_DEPTH; ++depth) {
        Q9_AliasList *e;
        const char *el, *rest;
        uint32_t len, tlen, rlen;
        char *next;

        if (cur[0] != Q9_PATH_DELIM || st->aliases == 0)
            break;
        el = element(cur, &len);
        e = find(st, el, len);
        if (e == 0)
            break;
        if (depth == MAX_DEPTH) {
            q9iox_free(buf, buf != 0 ? q9iox_strlen(buf) + 1U : 0U);
            return ERR_BPNAM;
        }
        rest = el + len;
        tlen = e->target_size - 1U;
        rlen = q9iox_strlen(rest);
        next = q9iox_alloc(tlen + rlen + 1U);
        if (next == 0) {
            q9iox_free(buf, buf != 0 ? q9iox_strlen(buf) + 1U : 0U);
            return ERR_MEMFUL;
        }
        memcpy(next, target_of(e), tlen);
        memcpy(next + tlen, rest, rlen + 1U);
        if (buf != 0)
            q9iox_free(buf, q9iox_strlen(buf) + 1U);
        buf = next;
        cur = buf;
    }
    *resolved = buf;
    return ERR_OK;
}
