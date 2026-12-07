//-------------------------------------------------------------------------------------------------
// File:         procs_x86.c
//
// Description:  Standalone Q9/x86 "procs" command: queries Q$GPrDbt and Q$GPrDsc and lists all
//               active processes with PID, parent PID, priority, queue and module name.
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
#include "q9x86_osproc.h"
#include "q9module_x86.h"

#define PROCS_TBL_BYTES  512U
#define PROCS_DESC_BYTES 512U
#define PROCS_DATA_BYTES 256U

typedef struct {
    uint32_t table[PROCS_TBL_BYTES / 4U];
    uint8_t desc[PROCS_DESC_BYTES];
    uint8_t pdata[PROCS_DATA_BYTES];
} ProcsState;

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
    ProcsState *st = (ProcsState *)state;
    uint32_t tbl_bytes = sizeof(st->table);
    uint32_t slots;
    uint32_t pid;
    int32_t rc;

    (void)fp;
    rc = q9_gprdbt(st->table, &tbl_bytes);
    if (rc < 0) {
        q9_puts(Q9_PATH_STDERR, "procs: Q$GPrDbt error ");
        q9_putu32(Q9_PATH_STDERR, (uint32_t)(-rc));
        q9_putln(Q9_PATH_STDERR, "");
        return 1;
    }
    slots = st->table[0];
    if ((slots + 1U) * 4U > tbl_bytes)
        slots = (tbl_bytes / 4U) - 1U;

    q9_putln(Q9_PATH_STDOUT, "PID  PPID PRIO Q  MODULE");
    for (pid = 1U; pid <= slots; ++pid) {
        uint32_t dlen = sizeof(st->desc);
        uint32_t plen = sizeof(st->pdata);
        uint32_t parent;
        uint16_t prio;
        uint8_t qch;
        const char *mname = "<kernel>";

        if (st->table[pid] == 0U)
            continue;
        if (q9_gprdsc(pid, 1U, st->desc, &dlen) < 0)
            continue;
        parent = get32(st->desc, Q9X_OD_PARENT);
        prio = get16(st->desc, Q9X_OD_PRIORITY);
        qch = (uint8_t)(get32(st->desc, Q9X_OD_QUEUE) & 0xFFU);
        if (qch < 32U || qch > 126U)
            qch = (uint8_t)'-';
        if (q9_gprdsc(pid, 2U, st->pdata, &plen) == 0 && plen >= 16U) {
            const Q9_ModuleHeader *mh =
                (const Q9_ModuleHeader *)(uintptr_t)get32(st->pdata, Q9X_PDA_MODULE);
            if (mh != 0 && mh->sync == Q9_MOD_SYNC)
                mname = (const char *)mh + mh->name;
        }
        q9_putu32(Q9_PATH_STDOUT, pid);
        q9_puts(Q9_PATH_STDOUT, "    ");
        q9_putu32(Q9_PATH_STDOUT, parent);
        q9_puts(Q9_PATH_STDOUT, "    ");
        q9_putu32(Q9_PATH_STDOUT, prio);
        q9_puts(Q9_PATH_STDOUT, "  ");
        (void)q9_write(Q9_PATH_STDOUT, &qch, 1U);
        q9_puts(Q9_PATH_STDOUT, "  ");
        q9_putln(Q9_PATH_STDOUT, mname);
    }
    return 0;
}

#pragma GCC visibility pop
