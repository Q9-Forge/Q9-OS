//-------------------------------------------------------------------------------------------------
// File:         q9x86_info.c
//
// Description:  Information and cache services. Utilities read kernel tables through them: the
//               process table (Q$Gprdbt), a process descriptor or process data record (Q$Gprdsc)
//               and the free memory list (Q$Gblkmp), the module behind an address (Q$Modaddr) and
//               the system identification (Q$Sysid); Q$Suser changes the user ID. Q$Cctl is
//               accepted; the x86 caches need no software maintenance.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants instead of numbers                                       | cla
// 26-11-25| 0.12| Comments: error names instead of numbers, named offsets, wording         | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_info.h"
#include "q9x86_config.h"
#include "q9x86_errno.h"
#include "q9x86_moddir.h"
#include "q9x86_module.h"
#include "q9x86_osproc.h"
#include "q9x86_string.h"
#include "q9x86_svcnum.h"
#include "q9x86_sysglob.h"

#define KERNEL_SERVICE_TAG 0x51395356U  /* same tag as in q9x86_svc.c */
#define MODULE_CRC_CONSTANT 0x00800FE3U /* CRC over a whole valid module */
#define CRC24_MASK        0x00FFFFFFU /* 24 bits */
#define CRC24_CARRY       0x01000000U /* bit shifted out of the 24 bits */
#define CRC24_POLY        0x00800063U /* generator polynomial */
#define CRC24_START       0x00FFFFFFU /* start value */

/* Q$Strap table: pairs of u32 (vector, routine), ended by STRAP_END. */
#define STRAP_VECTOR      0U
#define STRAP_ROUTINE     4U
#define STRAP_ENTRY_SIZE  8U
#define STRAP_END         0xFFFFFFFFU

/* Largest copies per record type of Q$Gprdsc (Q9 interface). */
#define GPRDSC_DESC_MAX   0x416EU   /* process descriptor incl. stack */
#define GPRDSC_DATA_MAX   0x04DCU   /* process data record */
#define GPRDSC_TYPE_DESC  1U
#define GPRDSC_TYPE_DATA  2U
#define GPRDSC_EDITION_MAX 2U       /* newest block edition */

#define GPRDSC_OLD_MAX    0x452EU   /* edition 1 record */

/* Q$Sysid processor type: the kernel is built for the 80386. */
#define SYSID_MPU_386     80386U

/* Q$Cctl from user state: flags a non-superuser may use. */
#define CCTL_USER_FLAGS   0x00000144U

/*
 * Edition 1 of Q$Gprdsc returns an older record that combines parts of
 * the descriptor and of the process data in another order. Each part:
 * offset in that record, offset in our descriptor or data record, size.
 * This is a translation table between two record layouts, so the offsets
 * of the old record stay numbers; the comment of each row names its content.
 */
typedef struct {
    uint16_t to;
    uint16_t from;
    uint16_t size;
} OldPart;

static const OldPart old_desc_parts[] = {
    { 0x000U, 0x000U, 0x000CU },    /* IDs */
    { 0x024U, 0x018U, 0x0060U },    /* priority, age, state, queue, ... */
    { 0x094U, 0x084U, 0x0030U },    /* signals */
    { 0x0D8U, Q9X_OD_LAST_SVC, 0x000CU },   /* last service, call counters */
    { 0x1FCU, 0x0C0U, 0x0004U },
    { 0x308U, 0x0C4U, 0x0008U },
    { 0x4D8U, 0x0CCU, 0x0034U },    /* debugger */
    { 0x50CU, 0x110U, 0x0004U },
    { 0x52CU, 0x160U, 0x4000U },    /* system stack */
};

static const OldPart old_data_parts[] = {
    { 0x00CU, Q9X_PDA_USER, 0x0004U },      /* group.user */
    { 0x020U, Q9X_PDA_MODULE, 0x0004U },    /* primary module */
    { 0x084U, 0x014U, 0x0010U },
    { 0x0C4U, Q9X_PDA_IO, 0x0004U },        /* I/O data */
    { 0x0E4U, 0x03CU, 0x0118U },
    { 0x200U, 0x154U, 0x0084U },
    { 0x044U, Q9X_PDA_EXIT_STATUS, 0x0004U }, /* exit status */
    { 0x310U, Q9X_PDA_EXC_ROUTINES, 0x01C8U }, /* exception routines up to the trap handlers */
};

//-------------------------------------------------------------------------------------------------
// Function:     copy_parts
// Description:  Copy parts of one of our records into the edition 1 record, clipped to the
//               caller's count; bytes beyond our record are returned as zero.
// Parameter:    uint8_t *to                      edition 1 record of the caller
//               uint32_t count                   size of that record in bytes
//               const uint8_t *from              our record
//               uint32_t have                    size of our record in bytes
//               const OldPart *parts             part table
//               uint32_t n                       number of entries in the part table
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void copy_parts(uint8_t *to, uint32_t count, const uint8_t *from,
                       uint32_t have, const OldPart *parts, uint32_t n)
{
    uint32_t i;
    uint32_t k;

    for (i = 0U; i < n; ++i) {
        for (k = 0U; k < parts[i].size && parts[i].to + k < count; ++k) {
            uint32_t source = (uint32_t)parts[i].from + k;

            to[parts[i].to + k] = source < have ? from[source] : 0U;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     copy_record
// Description:  Copy the first count bytes of a record we keep in a shorter form; the part beyond
//               our record is returned as zero.
// Parameter:    uint8_t *to                      destination
//               const uint8_t *from              our record
//               uint32_t have                    size of our record
//               uint32_t count                   bytes requested
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void copy_record(uint8_t *to, const uint8_t *from, uint32_t have,
                        uint32_t count)
{
    uint32_t part = count < have ? count : have;

    memcpy(to, from, part);
    if (count > part)
        memset(to + part, 0, count - part);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_gprdbt
// Description:  Q$Gprdbt: copy the process table (count, then one descriptor address per process
//               ID) into the caller's buffer; the count is clipped to the table size and returned.
// Parameter:    uint8_t *block                   parameter block (Q9X_GPRDBT_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_gprdbt(uint8_t *block, void *context)
{
    uint8_t *buffer = (uint8_t *)Q9X_PbGet32(block, Q9X_GPRDBT_BUFFER);
    uint32_t count = Q9X_PbGet32(block, Q9X_GPRDBT_COUNT);
    uint32_t size;

    (void)context;
    if (Q9X_g.os_proc_table == NULL)
        return Q9_ERR_UNKSVC;
    size = 4U * Q9X_PbGet32(Q9X_g.os_proc_table, 0U) + 4U;
    if (count > size)
        count = size;
    Q9X_PbPut32(block, Q9X_GPRDBT_COUNT, count);
    memcpy(buffer, Q9X_g.os_proc_table, count);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_gprdsc
// Description:  Q$Gprdsc: copy the descriptor (type 1) or the process data record (type 2) of a
//               process. Edition 1 callers get the older combined record instead (see
//               old_desc_parts/old_data_parts).
// Parameter:    uint8_t *block                   parameter block (Q9X_GPRDSC_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_IPRCID (no such process),
//                                                Q9_ERR_PARAM (bad type).
//-------------------------------------------------------------------------------------------------
static uint32_t svc_gprdsc(uint8_t *block, void *context)
{
    uint32_t id = Q9X_PbGet32(block, Q9X_GPRDSC_PROCID);
    uint8_t *buffer = (uint8_t *)Q9X_PbGet32(block, Q9X_GPRDSC_BUFFER);
    uint32_t count = Q9X_PbGet32(block, Q9X_GPRDSC_COUNT);
    uint32_t type;
    Q9X_Process *process;

    (void)context;
    if (id == 0U || id > Q9X_PID_MAX)
        return Q9_ERR_IPRCID;
    process = Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)id);
    if (process == NULL || process->os_desc == NULL)
        return Q9_ERR_IPRCID;

    size_t owned = process->memory_size + process->kstack_size;
    if (process->os_desc) owned += Q9X_OD_SIZE;
    if (process->os_data) owned += Q9X_PDA_SIZE;
    for (uint32_t i = 0; i < Q9X_PROC_MEMBLOCKS; ++i)
        if (process->blocks[i].address) owned += process->blocks[i].size;
    Q9X_PbPut32(process->os_desc, Q9X_OD_OWNED_MEMORY, (uint32_t)owned);

    if (Q9X_PbGet16(block, Q9X_PB_EDITION) < 2U) {
        if (count > GPRDSC_OLD_MAX)
            count = GPRDSC_OLD_MAX;
        memset(buffer, 0, count);
        copy_parts(buffer, count, process->os_desc, Q9X_OD_SIZE,
                   old_desc_parts,
                   sizeof(old_desc_parts) / sizeof(old_desc_parts[0]));
        copy_parts(buffer, count, process->os_data, Q9X_PDA_SIZE,
                   old_data_parts,
                   sizeof(old_data_parts) / sizeof(old_data_parts[0]));
        Q9X_PbPut32(block, Q9X_GPRDSC_COUNT, count);
        return Q9_ERR_OK;
    }

    type = Q9X_PbGet32(block, Q9X_GPRDSC_TYPE);
    if (type == GPRDSC_TYPE_DESC) {
        if (count > GPRDSC_DESC_MAX)
            count = GPRDSC_DESC_MAX;
        copy_record(buffer, process->os_desc, Q9X_OD_SIZE, count);
    } else if (type == GPRDSC_TYPE_DATA) {
        if (count > GPRDSC_DATA_MAX)
            count = GPRDSC_DATA_MAX;
        copy_record(buffer, process->os_data, Q9X_PDA_SIZE, count);
    } else {
        return Q9_ERR_PARAM;
    }
    Q9X_PbPut32(block, Q9X_GPRDSC_COUNT, count);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_gblkmp
// Description:  Q$Gblkmp: report the free memory blocks at or above a start address as (address,
//               size) pairs, ended by a zero pair when room is left, plus the allocation granule,
//               the number of free blocks and the totals.
// Parameter:    uint8_t *block                   parameter block (Q9X_GBLKMP_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_gblkmp(uint8_t *block, void *context)
{
    uint32_t start = Q9X_PbGet32(block, Q9X_GBLKMP_START);
    uint8_t *out = (uint8_t *)Q9X_PbGet32(block, Q9X_GBLKMP_BUFFER);
    uint32_t room = Q9X_PbGet32(block, Q9X_GBLKMP_SIZE) / 8U;
    const Q9X_ArenaBlock *free_block;
    uint32_t segments = 0U;
    uint32_t free_bytes = 0U;

    (void)context;
    for (free_block = Q9X_g.arena.free_list; free_block != NULL;
         free_block = free_block->next) {
        if ((uint32_t)free_block >= start && room != 0U) {
            Q9X_PbPut32(out, 0U, (uint32_t)free_block);
            Q9X_PbPut32(out, 4U, (uint32_t)free_block->size);
            out += 8;
            --room;
        }
        ++segments;
        free_bytes += (uint32_t)free_block->size;
    }
    if (room != 0U) {
        Q9X_PbPut32(out, 0U, 0U);
        Q9X_PbPut32(out, 4U, 0U);
    }
    Q9X_PbPut32(block, Q9X_GBLKMP_MIN, Q9X_ARENA_GRANULE);
    Q9X_PbPut32(block, Q9X_GBLKMP_SEGS, segments);
    Q9X_PbPut32(block, Q9X_GBLKMP_TOTAL, (uint32_t)Q9X_g.arena.total_size);
    Q9X_PbPut32(block, Q9X_GBLKMP_FREE, free_bytes);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_modaddr
// Description:  Q$Modaddr: find the module that contains an address (utilities use it to name the
//               driver behind an interrupt routine).
// Parameter:    uint8_t *block                   parameter block (Q9X_MODADDR_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_MNF.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_modaddr(uint8_t *block, void *context)
{
    uint32_t address = Q9X_PbGet32(block, Q9X_MODADDR_ADDRESS);
    uint32_t i;

    (void)context;
    for (i = 0U; i < Q9X_g.moddir.capacity; ++i) {
        const Q9X_ModDirEntry *entry = &Q9X_g.moddir.entries[i];
        uint32_t start = (uint32_t)entry->module;

        if (entry->module != NULL && address >= start &&
            address - start < entry->info.size) {
            Q9X_PbPut32(block, Q9X_MODADDR_HEAD, start);
            return Q9_ERR_OK;
        }
    }
    return Q9_ERR_MNF;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_suser
// Description:  Q$Suser: change the group.user ID of the caller. The superuser may take any ID;
//               others only the owner of their primary module, unless that module belongs to the
//               superuser.
// Parameter:    uint8_t *block                   parameter block (Q9X_SUSER_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_PERMIT.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_suser(uint8_t *block, void *context)
{
    Q9X_Process *current = Q9X_g.sched.current;
    uint32_t id = Q9X_PbGet32(block, Q9X_SUSER_ID);

    (void)context;
    if (current->os_data == NULL)
        return Q9_ERR_PERMIT;
    if (Q9X_PbGet16(current->os_data, Q9X_PDA_USER) != 0U) {
        const Q9X_ModDirEntry *entry = current->module_entry;
        uint32_t owner;

        if (entry == NULL)
            return Q9_ERR_PERMIT;
        owner = Q9X_PbGet32(entry->module, Q9X_MH_OWNER);
        if ((owner & Q9X_OWNER_USER_MASK) != 0U && id != owner)
            return Q9_ERR_PERMIT;
    }
    Q9X_PbPut32(current->os_data, Q9X_PDA_USER, id);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     copy_text
// Description:  Copy a NUL-terminated text into a caller buffer of Q9X_SYSID_TEXT_MAX bytes
//               (clipped, always terminated).
// Parameter:    char *to                         caller buffer
//               const char *text                 text to copy
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void copy_text(char *to, const char *text)
{
    uint32_t i;

    for (i = 0U; i + 1U < Q9X_SYSID_TEXT_MAX && text[i] != '\0'; ++i)
        to[i] = text[i];
    to[i] = '\0';
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_sysid
// Description:  Q$Sysid: identify the system: numbers in the block, the system name and the
//               copyright line in caller buffers (the third text, when asked for, is empty). The
//               texts are our own.
// Parameter:    uint8_t *block                   parameter block (Q9X_SYSID_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_BPADDR.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_sysid(uint8_t *block, void *context)
{
    char *ident = (char *)Q9X_PbGet32(block, Q9X_SYSID_IDENT);
    char *copyright = (char *)Q9X_PbGet32(block, Q9X_SYSID_COPYRIGHT);
    char *extra = (char *)Q9X_PbGet32(block, Q9X_SYSID_EXTRA);

    (void)context;
    if (ident == NULL || copyright == NULL)
        return Q9_ERR_BPADDR;
    Q9X_PbPut32(block, Q9X_SYSID_OEM, 0U);
    Q9X_PbPut32(block, Q9X_SYSID_SERIAL, 0U);
    Q9X_PbPut32(block, Q9X_SYSID_MPU, SYSID_MPU_386);
    Q9X_PbPut32(block, Q9X_SYSID_OSTYPE, 0U);
    Q9X_PbPut32(block, Q9X_SYSID_FPU, 0U);
    Q9X_PbPut32(block, Q9X_SYSID_ZONE, 0U);
    Q9X_PbPut32(block, Q9X_SYSID_RESV1, 0U);
    Q9X_PbPut32(block, Q9X_SYSID_RESV2, 0U);
    copy_text(ident, "Q9-OS/x86 kernel " Q9X_KERNEL_VERSION);
    copy_text(copyright, "Copyright (c) the Q9-OS project");
    if (extra != NULL)
        copy_text(extra, "");
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     crc24
// Description:  Run the 24-bit module CRC (polynomial 0x800063) over a memory range.
// Parameter:    const uint8_t *data              first byte
//               uint32_t count                   number of bytes
//               uint32_t crc                     accumulator to continue from (low 24 bits used)
// Return:       uint32_t                         The new accumulator (24 bits).
//-------------------------------------------------------------------------------------------------
static uint32_t crc24(const uint8_t *data, uint32_t count, uint32_t crc)
{
    uint32_t i;
    uint32_t bit;

    crc &= CRC24_MASK;
    for (i = 0U; i < count; ++i) {
        crc ^= (uint32_t)data[i] << 16;
        for (bit = 0U; bit < 8U; ++bit) {
            crc <<= 1;
            if ((crc & CRC24_CARRY) != 0U)
                crc ^= CRC24_POLY;
        }
        crc &= CRC24_MASK;
    }
    return crc;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_crc
// Description:  Q$Crc: run the 24-bit module CRC (polynomial 0x800063) over a memory range,
//               continuing from the accumulator in the block. Started with 0xFFFFFF over a whole
//               module including its stored CRC, the result is the constant 0x800FE3 (ident checks
//               modules this way).
// Parameter:    uint8_t *block                   parameter block (Q9X_CRC_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_crc(uint8_t *block, void *context)
{
    const uint8_t *data = (const uint8_t *)Q9X_PbGet32(block, Q9X_CRC_START);
    uint32_t count = Q9X_PbGet32(block, Q9X_CRC_COUNT);

    (void)context;
    Q9X_PbPut32(block, Q9X_CRC_ACCUM,
                crc24(data, count, Q9X_PbGet32(block, Q9X_CRC_ACCUM)));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_setcrc
// Description:  Q$Setcrc: renew header parity and CRC of a module in memory: the CRC runs over all
//               bytes but the last four, then over one zero byte; the last four bytes become 0 and
//               the complemented CRC (high byte first).
// Parameter:    uint8_t *block                   parameter block (Q9X_SETCRC_HEAD)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, or Q9_ERR_BMID when there is no module
//                                                header.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_setcrc(uint8_t *block, void *context)
{
    uint8_t *mod = (uint8_t *)Q9X_PbGet32(block, Q9X_SETCRC_HEAD);
    static const uint8_t zero = 0U;
    uint16_t parity = 0U;
    uint32_t size;
    uint32_t crc;
    uint32_t i;

    (void)context;
    if (mod == NULL || Q9X_PbGet16(mod, Q9X_MH_SYNC) != Q9X_MODULE_SYNC)
        return Q9_ERR_BMID;
    size = Q9X_PbGet32(mod, Q9X_MH_SIZE);
    if (size < Q9X_MH_PARITY + 6U)
        return Q9_ERR_BMID;
    for (i = 0U; i < Q9X_MH_PARITY; i += 2U)
        parity ^= Q9X_PbGet16(mod, i);
    Q9X_PbPut16(mod, Q9X_MH_PARITY, (uint16_t)~parity);
    crc = crc24(mod, size - 4U, CRC24_START);
    crc = crc24(&zero, 1U, crc) ^ CRC24_MASK;
    mod[size - 4U] = 0U;
    mod[size - 3U] = (uint8_t)(crc >> 16);
    mod[size - 2U] = (uint8_t)(crc >> 8);
    mod[size - 1U] = (uint8_t)crc;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_vmodul
// Description:  Q$Vmodul (system state): validate a module that the caller built or read into its
//               own memory (sync word, header parity, size inside the block, CRC) and enter it in
//               the module directory with link count 0. The memory stays the caller's. pkman
//               registers its device modules this way.
// Parameter:    uint8_t *block                   parameter block (Q9X_VMODUL_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BMID, Q9_ERR_BMHP,
//                                                Q9_ERR_BMCRC, Q9_ERR_KWNMOD or Q9_ERR_DIRFUL.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_vmodul(uint8_t *block, void *context)
{
    const uint8_t *mod = (const uint8_t *)Q9X_PbGet32(block, Q9X_VMODUL_HEAD);
    uint32_t room = Q9X_PbGet32(block, Q9X_VMODUL_SIZE);
    uint32_t size;

    (void)context;
    if (mod == NULL || room < Q9X_MH_PARITY + 2U ||
        Q9X_PbGet16(mod, Q9X_MH_SYNC) != Q9X_MODULE_SYNC)
        return Q9_ERR_BMID;
    size = Q9X_PbGet32(mod, Q9X_MH_SIZE);
    if (size > room || size < Q9X_MH_PARITY + 6U)
        return Q9_ERR_BMID;
    if (crc24(mod, size, CRC24_START) != MODULE_CRC_CONSTANT)
        return Q9_ERR_BMCRC;
    return Q9X_ModDirInsert(&Q9X_g.moddir, mod, size, NULL);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_strap
// Description:  Q$Strap: record exception routines of the caller. The table holds (vector,
//               routine) pairs up to vector -1; each routine and the given exception stack go into
//               the process data. A vector beyond 15 stops the table with error Q9_ERR_BADVEC.
// Parameter:    uint8_t *block                   parameter block (Q9X_STRAP_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BADVEC or Q9_ERR_BPADDR.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_strap(uint8_t *block, void *context)
{
    const uint8_t *table = (const uint8_t *)Q9X_PbGet32(block, Q9X_STRAP_TABLE);
    uint32_t stack = Q9X_PbGet32(block, Q9X_STRAP_STACK);
    uint8_t *data = Q9X_g.sched.current->os_data;

    (void)context;
    if (table == NULL || data == NULL)
        return Q9_ERR_BPADDR;
    for (;; table += STRAP_ENTRY_SIZE) {
        uint32_t vector = Q9X_PbGet32(table, STRAP_VECTOR);
        uint32_t routine = Q9X_PbGet32(table, STRAP_ROUTINE);

        if (vector == STRAP_END)
            return Q9_ERR_OK;
        if (vector >= Q9X_PDA_EXC_COUNT)
            return Q9_ERR_BADVEC;
        Q9X_PbPut32(data, Q9X_PDA_EXC_ROUTINES + 4U * vector, routine);
        if (routine != 0U)
            Q9X_PbPut32(data, Q9X_PDA_EXC_STACKS + 4U * vector, stack);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     flush_cache
// Description:  Cache flush routine handed out by Q$Cctl to system-state callers. Nothing to do:
//               the caches of the PC are coherent for DMA and code.
// Parameter:    void                             no parameter
// Return:       uint32_t                         0 (no error).
//-------------------------------------------------------------------------------------------------
static uint32_t flush_cache(void)
{
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_cctl_user
// Description:  Q$Cctl from user state: the block has 0x18 bytes, and only the superuser may use
//               flags beyond the plain flush flags.
// Parameter:    uint8_t *block                   parameter block (Q9X_CCTL_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_PARAM.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_cctl_user(uint8_t *block, void *context)
{
    const Q9X_Process *current = Q9X_g.sched.current;
    uint32_t control = Q9X_PbGet32(block, Q9X_CCTL_CONTROL);

    (void)context;
    if (Q9X_PbGet32(block, Q9X_PB_PARAMSIZE) != Q9X_CCTL_USER_BLOCK)
        return Q9_ERR_PARAM;
    if ((control & ~CCTL_USER_FLAGS) != 0U && current->os_data != NULL &&
        Q9X_PbGet16(current->os_data, Q9X_PDA_USER) != 0U)
        return Q9_ERR_PARAM;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_cctl_system
// Description:  Q$Cctl from system state: the block has 0x20 bytes; with the "get routine" flag
//               the caller receives the flush routine and its globals to call it directly later.
// Parameter:    uint8_t *block                   parameter block (Q9X_CCTL_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_PARAM.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_cctl_system(uint8_t *block, void *context)
{
    (void)context;
    if (Q9X_PbGet32(block, Q9X_PB_PARAMSIZE) != Q9X_CCTL_SYS_BLOCK)
        return Q9_ERR_PARAM;
    if ((Q9X_PbGet32(block, Q9X_CCTL_CONTROL) & Q9X_CCTL_GET_ROUTINE) != 0U) {
        Q9X_PbPut32(block, Q9X_CCTL_ROUTINE, (uint32_t)flush_cache);
        Q9X_PbPut32(block, Q9X_CCTL_GLOBALS, (uint32_t)Q9X_g.os_globals);
    }
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     install
// Description:  Install one service (block edition 1) in the given dispatch tables.
// Parameter:    uint32_t tables                  Q9X_SVC_USER and/or Q9X_SVC_SYSTEM
//               uint32_t code                    service code
//               Q9X_SvcHandler handler           handler routine
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void install(uint32_t tables, uint32_t code, Q9X_SvcHandler handler)
{
    (void)Q9X_SvcSet(&Q9X_g.svc, tables, code, (uint32_t)handler, 0U,
                     KERNEL_SERVICE_TAG, Q9X_SVC_EDITION, Q9X_SVC_EDITION);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_InfoInstall
// Description:  Install the information services in both dispatch tables.
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_InfoInstall(void)
{
    install(Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_GPRDBT, svc_gprdbt);
    /* Q$Gprdsc accepts block editions 1 and 2. */
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_GPRDSC,
                     (uint32_t)svc_gprdsc, 0U, KERNEL_SERVICE_TAG,
                     Q9X_SVC_EDITION, GPRDSC_EDITION_MAX);
    install(Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_GBLKMP, svc_gblkmp);
    install(Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_MODADDR, svc_modaddr);
    install(Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_SUSER, svc_suser);
    install(Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_SYSID, svc_sysid);
    install(Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_CRC, svc_crc);
    install(Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_SETCRC, svc_setcrc);
    install(Q9X_SVC_SYSTEM, Q9_SVC_VMODUL, svc_vmodul);
    install(Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_STRAP, svc_strap);
    install(Q9X_SVC_USER, Q9_SVC_CCTL, svc_cctl_user);
    install(Q9X_SVC_SYSTEM, Q9_SVC_CCTL, svc_cctl_system);
}
