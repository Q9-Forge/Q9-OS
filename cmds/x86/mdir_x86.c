//-------------------------------------------------------------------------------------------------
// File:         mdir_x86.c
//
// Description:  Standalone Q9/x86 "mdir" command: queries Q$GModDr and lists all modules in the
//               kernel module directory with size and link count.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rt_x86.h"
#include "q9x86_mdnode.h"

#define MAX_NODES       64U
#define BUF_BYTES       (MAX_NODES * Q9X_MD_NODE_SIZE)

#pragma GCC visibility push(hidden)

static uint16_t get16(const uint8_t *p, uint32_t off)
{
    return (uint16_t)(p[off] | ((uint16_t)p[off + 1U] << 8));
}

static uint32_t get32(const uint8_t *p, uint32_t off)
{
    return (uint32_t)get16(p, off) | ((uint32_t)get16(p, off + 2U) << 16);
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    uint8_t *buf = (uint8_t *)state;
    uint32_t count = BUF_BYTES;
    uint32_t i;
    uint32_t shown = 0U;
    int32_t rc;

    (void)fp;
    rc = q9_gmoddr(buf, &count);
    if (rc < 0) {
        q9_puts(Q9_PATH_STDERR, "mdir: Q$GModDr error ");
        q9_putu32(Q9_PATH_STDERR, (uint32_t)(-rc));
        q9_putln(Q9_PATH_STDERR, "");
        return 1;
    }

    q9_putln(Q9_PATH_STDOUT, "Module directory:");
    for (i = 0U; i + Q9X_MD_NODE_SIZE <= count; i += Q9X_MD_NODE_SIZE) {
        const uint8_t *node = buf + i;
        uint32_t status = get32(node, Q9X_MD_STATUS);
        const char *name = (const char *)(uintptr_t)get32(node, Q9X_MD_NAME);
        uint32_t size = get32(node, Q9X_MD_SIZE);
        uint16_t links = get16(node, Q9X_MD_LINKS);

        if ((status & Q9X_MDS_DIRECTORY) != 0U || name == 0)
            continue;
        q9_puts(Q9_PATH_STDOUT, "  ");
        q9_puts(Q9_PATH_STDOUT, name);
        q9_puts(Q9_PATH_STDOUT, " (");
        q9_putu32(Q9_PATH_STDOUT, size);
        q9_puts(Q9_PATH_STDOUT, " B, links ");
        q9_putu32(Q9_PATH_STDOUT, links);
        q9_putln(Q9_PATH_STDOUT, ")");
        ++shown;
    }
    q9_putu32(Q9_PATH_STDOUT, shown);
    q9_putln(Q9_PATH_STDOUT, " module(s)");
    return 0;
}

#pragma GCC visibility pop
