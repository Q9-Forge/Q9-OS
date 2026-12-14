//-------------------------------------------------------------------------------------------------
// File:         q9m68k_procapi.c
//
// Description:  Process services without a process switch: Q$GProcP, Q$ID, Q$SPrior, Q$SUser,
//               Q$CpyMem, Q$GPrDsc, Q$AProc, Q$GPrDBT, and the mapping between process ids and
//               descriptors. The register bridges are in q9m68k_entry.a.
// Owner:        cla / afoe
// Version:      0.14
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-26| 0.11| Q$AProc: no immediate switch inside a manager service                   | cla
// 26-11-27| 0.12| Descriptor size and shift from q9m68k_config.h                           | cla
// 26-11-28| 0.13| Descriptor size at run time: multiply/divide instead of the shift        | cla
// 26-12-13| 0.14| Q$CpyMem: process id 0 is system memory (as on OS-9; mdir reads modules)  | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Q$GProcP  in:  D0.w = process id           out: A1 = process descriptor
// Q$ID      out: D0.w = process id, D1.l = group/user, D2.w = priority
// Q$SPrior  in:  D0.w = process id, D1.w = priority (0 lowest .. 65535 highest)
// Q$SUser   in:  D1.l = group/user
// Q$CpyMem  in:  D0.w = owner process id (0 = system memory), D1.l = bytes, A0 = source,
//                A1 = own buffer
// Q$GPrDsc  in:  D0.w = process id, D1.w = bytes, A0 = buffer (read only)
// Q$AProc   in:  A0 = process descriptor (system state)
// Q$GPrDBT  in:  D1.l = maximum bytes, A0 = buffer      out: D1.l = bytes copied
// Errors: carry set, D1.w = $E0 (illegal process id) or $A4 (no permission).
//
// The process id is the 1-based slot number in the process pool.

#include "q9m68k_config.h"

extern void Q9M_SchedInsert(unsigned long desc);                               // q9m68k_sched.c
extern int Q9M_SchedHoldSwitch(unsigned long current);                         // q9m68k_sched.c
extern void Q9M_SchedSetPriority(unsigned long desc, unsigned short priority); // q9m68k_sched.c

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL
#endif
#ifndef Q9M_PROCPOOL_BASE_ADDR
#define Q9M_PROCPOOL_BASE_ADDR 0x1204UL
#endif
#ifndef Q9M_PROCPOOL_COUNT_ADDR
#define Q9M_PROCPOOL_COUNT_ADDR 0x1220UL
#endif
// Q9M_PROCDESC_SIZE: q9m68k_config.h (on the target D_ProcSz, set from the init module at
// start-up; any multiple of 16, so id <-> address multiplies and divides)
#ifndef Q9M_PROCDESC_STATE_OFF
#define Q9M_PROCDESC_STATE_OFF 0x1DUL
#endif
#ifndef Q9M_PROCDESC_PRIORITY_OFF
#define Q9M_PROCDESC_PRIORITY_OFF 0x19UL
#endif
#ifndef Q9M_PROCDESC_USER_OFF
#define Q9M_PROCDESC_USER_OFF 0x14UL  // group/user, see q9m68k_firstproc.c
#endif
#ifndef Q9M_PROCDESC_SAVEDSP_OFF
#define Q9M_PROCDESC_SAVEDSP_OFF 0x08UL // saved stack pointer, see q9m68k_firstproc.c
#endif

// Scratch cells after the open cells; $1370/$1374 are diagnosis cells, so these start at $1380.
#ifndef Q9M_GPROCP_SCRATCH_PID
#define Q9M_GPROCP_SCRATCH_PID     0x1380UL // D0.w in
#endif
#ifndef Q9M_GPROCP_SCRATCH_DESC
#define Q9M_GPROCP_SCRATCH_DESC    0x1384UL // A1 out
#endif
#ifndef Q9M_GPROCP_SCRATCH_ERROR
#define Q9M_GPROCP_SCRATCH_ERROR   0x1388UL // D1.w out on error
#endif
#ifndef Q9M_GPROCP_SCRATCH_SUCCESS
#define Q9M_GPROCP_SCRATCH_SUCCESS 0x138CUL // 0/1
#endif
#ifndef Q9M_ID_SCRATCH_PID
#define Q9M_ID_SCRATCH_PID         0x1390UL // D0.w out
#endif
#ifndef Q9M_ID_SCRATCH_GROUPUSER
#define Q9M_ID_SCRATCH_GROUPUSER   0x1394UL // D1.l out
#endif
#ifndef Q9M_ID_SCRATCH_PRIORITY
#define Q9M_ID_SCRATCH_PRIORITY    0x1398UL // D2.w out
#endif
#ifndef Q9M_ID_SCRATCH_ERROR
#define Q9M_ID_SCRATCH_ERROR       0x139CUL // D1.w out on error
#endif
#ifndef Q9M_ID_SCRATCH_SUCCESS
#define Q9M_ID_SCRATCH_SUCCESS     0x13A0UL // 0/1
#endif

// Q$SPrior cells, after the memory owner table (ends at $1894, q9m68k_sysmem.c).
#ifndef Q9M_SPRIOR_SCRATCH_PID
#define Q9M_SPRIOR_SCRATCH_PID      0x18A0UL // Q9_u32: D0.w in
#endif
#ifndef Q9M_SPRIOR_SCRATCH_PRIORITY
#define Q9M_SPRIOR_SCRATCH_PRIORITY 0x18A4UL // Q9_u32: D1.w in
#endif
#ifndef Q9M_SPRIOR_SCRATCH_ERROR
#define Q9M_SPRIOR_SCRATCH_ERROR    0x18A8UL // Q9_u32: D1.w out on error
#endif
#ifndef Q9M_SPRIOR_SCRATCH_SUCCESS
#define Q9M_SPRIOR_SCRATCH_SUCCESS  0x18ACUL // Q9_u32: 0/1
#endif

#define Q9M_E_PRCID 0x00E0U  // illegal process id
#define Q9M_E_PERMIT 0x00A4U // no permission (must be super user)

// Q$AProc and Q$GPrDBT cells, after the Q$Julian block ($1930..$193C, q9m68k_date.c).
#ifndef Q9M_APROC_SCRATCH_DESC
#define Q9M_APROC_SCRATCH_DESC     0x1940UL // Q9_u32: A0 in
#define Q9M_APROC_SCRATCH_ERROR    0x1944UL // Q9_u32: D1.w out on error
#define Q9M_APROC_SCRATCH_SUCCESS  0x1948UL // Q9_u32: 0/1
#endif
#ifndef Q9M_APROC_SCRATCH_PREEMPT
#define Q9M_APROC_SCRATCH_PREEMPT  0x196CUL // Q9_u32: 1 = switch at once
#endif
#ifndef Q9M_GPRDBT_SCRATCH_BUF
#define Q9M_GPRDBT_SCRATCH_BUF     0x194CUL // Q9_u32: A0 in
#define Q9M_GPRDBT_SCRATCH_COUNT   0x1950UL // Q9_u32: D1.l in/out
#endif

// Q$GPrDsc cells, after the Q$GModDr block ($1910..$1914, q9m68k_moddir.c).
#ifndef Q9M_GPRDSC_SCRATCH_PID
#define Q9M_GPRDSC_SCRATCH_PID     0x1918UL // Q9_u32: D0.w in
#endif
#ifndef Q9M_GPRDSC_SCRATCH_COUNT
#define Q9M_GPRDSC_SCRATCH_COUNT   0x191CUL // Q9_u32: D1.w in
#endif
#ifndef Q9M_GPRDSC_SCRATCH_BUF
#define Q9M_GPRDSC_SCRATCH_BUF     0x1920UL // Q9_u32: A0 in
#endif
#ifndef Q9M_GPRDSC_SCRATCH_ERROR
#define Q9M_GPRDSC_SCRATCH_ERROR   0x1924UL // Q9_u32: D1.w out on error
#endif
#ifndef Q9M_GPRDSC_SCRATCH_SUCCESS
#define Q9M_GPRDSC_SCRATCH_SUCCESS 0x1928UL // Q9_u32: 0/1
#endif

// Q$SUser cells, after the Q$CmpNam block ($18B0..$18C0, q9m68k_iopath.c).
#ifndef Q9M_SUSER_SCRATCH_GROUPUSER
#define Q9M_SUSER_SCRATCH_GROUPUSER 0x18C4UL // Q9_u32: D1.l in
#endif
#ifndef Q9M_SUSER_SCRATCH_ERROR
#define Q9M_SUSER_SCRATCH_ERROR     0x18C8UL // Q9_u32: D1.w out on error
#endif
#ifndef Q9M_SUSER_SCRATCH_SUCCESS
#define Q9M_SUSER_SCRATCH_SUCCESS   0x18CCUL // Q9_u32: 0/1
#endif

// Q$CpyMem cells, right after Q$SUser.
#define Q9M_CPYMEM_SYSTEM_PID      0U       // Q$CpyMem owner id of system memory
#ifndef Q9M_CPYMEM_SCRATCH_PID
#define Q9M_CPYMEM_SCRATCH_PID     0x18D0UL // Q9_u32: D0.w in
#endif
#ifndef Q9M_CPYMEM_SCRATCH_COUNT
#define Q9M_CPYMEM_SCRATCH_COUNT   0x18D4UL // Q9_u32: D1.l in
#endif
#ifndef Q9M_CPYMEM_SCRATCH_SRC
#define Q9M_CPYMEM_SCRATCH_SRC     0x18D8UL // Q9_u32: A0 in
#endif
#ifndef Q9M_CPYMEM_SCRATCH_DST
#define Q9M_CPYMEM_SCRATCH_DST     0x18DCUL // Q9_u32: A1 in
#endif
#ifndef Q9M_CPYMEM_SCRATCH_ERROR
#define Q9M_CPYMEM_SCRATCH_ERROR   0x18E0UL // Q9_u32: D1.w out on error
#endif
#ifndef Q9M_CPYMEM_SCRATCH_SUCCESS
#define Q9M_CPYMEM_SCRATCH_SUCCESS 0x18E4UL // Q9_u32: 0/1
#endif

#define Q9M_PROCDESC_STATE_ACTIVE   'a'
#define Q9M_PROCDESC_STATE_WAITING  'w'
#define Q9M_PROCDESC_STATE_SLEEPING 's'
#define Q9M_PROCDESC_STATE_SEMA     'p'     // waits for a semaphore (q9m68k_sema.c)
#define Q9M_PROCDESC_STATE_ZOMBIE   'z'

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
static Q9_u16 Q9M_GetU16(Q9_u32 addr) { return *(volatile Q9_u16 *)addr; }
static void Q9M_SetU16(Q9_u32 addr, Q9_u16 value) { *(volatile Q9_u16 *)addr = value; }
static Q9_u8 Q9M_GetU8(Q9_u32 addr) { return *(volatile Q9_u8 *)addr; }
static void Q9M_SetU8(Q9_u32 addr, Q9_u8 value) { *(volatile Q9_u8 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcIsAllocated
// Description:  Tells whether a pool slot holds a process. Free slots carry the free list link
//               at offset 0, so only the known state letters mark a used slot (a missing 'p'
//               once made Q$Sema V fail for the first waiter).
// Parameter:    Q9_u32 desc                      pool slot
// Return:       int                              1 if used, else 0
//-------------------------------------------------------------------------------------------------
static int Q9M_ProcIsAllocated(Q9_u32 desc)
{
    Q9_u8 state = Q9M_GetU8(desc + Q9M_PROCDESC_STATE_OFF);
    return state == Q9M_PROCDESC_STATE_ACTIVE
        || state == Q9M_PROCDESC_STATE_WAITING
        || state == Q9M_PROCDESC_STATE_SLEEPING
        || state == Q9M_PROCDESC_STATE_SEMA
        || state == Q9M_PROCDESC_STATE_ZOMBIE;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcLookup
// Description:  Process id to descriptor.
// Parameter:    Q9_u16 pid                       process id
// Return:       Q9_u32                           descriptor, 0 for an invalid or free id
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcLookup(Q9_u16 pid)
{
    Q9_u32 base = Q9M_GetU32(Q9M_PROCPOOL_BASE_ADDR);
    Q9_u32 count = Q9M_GetU32(Q9M_PROCPOOL_COUNT_ADDR);
    Q9_u32 desc;

    if (pid == 0 || (Q9_u32)pid > count || base == 0)
        return 0;

    desc = base + ((Q9_u32)pid - 1UL) * Q9M_PROCDESC_SIZE;
    return Q9M_ProcIsAllocated(desc) ? desc : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcIdForDesc
// Description:  Descriptor to process id. Range and alignment are checked, so a stray pointer
//               in the current process cell does not pass as a valid id.
// Parameter:    Q9_u32 desc                      descriptor
// Return:       Q9_u16                           process id, 0 if desc is no used pool slot
//-------------------------------------------------------------------------------------------------
Q9_u16 Q9M_ProcIdForDesc(Q9_u32 desc)
{
    Q9_u32 base = Q9M_GetU32(Q9M_PROCPOOL_BASE_ADDR);
    Q9_u32 count = Q9M_GetU32(Q9M_PROCPOOL_COUNT_ADDR);
    Q9_u32 size = Q9M_PROCDESC_SIZE;
    Q9_u32 delta;
    Q9_u32 index;

    if (base == 0 || count == 0 || desc < base)
        return 0;

    delta = desc - base;
    index = delta / size;
    if (index * size != delta
        || index >= count
        || !Q9M_ProcIsAllocated(desc))
        return 0;

    return (Q9_u16)(index + 1UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysGProcPImpl / Q9M_SysIDImpl
// Description:  Bridges for Q$GProcP and Q$ID. Group/user is a real descriptor field: set to
//               0.0 when a process is created, inherited by Q$Fork, changed only by Q$SUser.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysGProcPImpl(void)
{
    Q9_u16 pid = Q9M_GetU16(Q9M_GPROCP_SCRATCH_PID);
    Q9_u32 desc = Q9M_ProcLookup(pid);

    if (desc == 0) {
        Q9M_SetU16(Q9M_GPROCP_SCRATCH_ERROR, Q9M_E_PRCID);
        Q9M_SetU16(Q9M_GPROCP_SCRATCH_SUCCESS, 0);
        return;
    }

    Q9M_SetU32(Q9M_GPROCP_SCRATCH_DESC, desc);
    Q9M_SetU16(Q9M_GPROCP_SCRATCH_SUCCESS, 1);
}

void Q9M_SysIDImpl(void)
{
    Q9_u32 desc = Q9M_GetU32(Q9_D_PROC);
    Q9_u16 pid = Q9M_ProcIdForDesc(desc);

    if (pid == 0) {
        Q9M_SetU16(Q9M_ID_SCRATCH_ERROR, Q9M_E_PRCID);
        Q9M_SetU16(Q9M_ID_SCRATCH_SUCCESS, 0);
        return;
    }

    Q9M_SetU16(Q9M_ID_SCRATCH_PID, pid);
    Q9M_SetU32(Q9M_ID_SCRATCH_GROUPUSER,
               Q9M_GetU32(desc + Q9M_PROCDESC_USER_OFF));
    Q9M_SetU16(Q9M_ID_SCRATCH_PRIORITY,
                (Q9_u16)Q9M_GetU8(desc + Q9M_PROCDESC_PRIORITY_OFF));
    Q9M_SetU16(Q9M_ID_SCRATCH_SUCCESS, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSPrior
// Description:  Q$SPrior. The priority is kept in the low byte of the priority word, so values
//               are cut to 0..255. A process in the active queue gets its age set at once; the
//               running process keeps its time slice (no switch inside the call).
// Parameter:    Q9_u16 pid                       process id
//               Q9_u16 priority                  new priority
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcSPrior(Q9_u16 pid, Q9_u16 priority, Q9_u16 *outError)
{
    Q9_u32 desc = Q9M_ProcLookup(pid);

    *outError = 0;

    if (desc == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }

    Q9M_SchedSetPriority(desc, priority);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSPriorImpl
// Description:  Bridge for Q$SPrior.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSPriorImpl(void)
{
    Q9_u16 pid      = Q9M_GetU16(Q9M_SPRIOR_SCRATCH_PID);
    Q9_u16 priority = Q9M_GetU16(Q9M_SPRIOR_SCRATCH_PRIORITY);
    Q9_u16 err      = 0;

    if (Q9M_ProcSPrior(pid, priority, &err)) {
        Q9M_SetU16(Q9M_SPRIOR_SCRATCH_SUCCESS, 1);
    } else {
        Q9M_SetU16(Q9M_SPRIOR_SCRATCH_ERROR, err);
        Q9M_SetU16(Q9M_SPRIOR_SCRATCH_SUCCESS, 0);
    }
}

#ifndef Q9M_PROCDESC_MODHDR_OFF
#define Q9M_PROCDESC_MODHDR_OFF 0x38UL  // primary module, see q9m68k_firstproc.c
#endif
#define Q9M_MH_OWNER_OFF        0x08UL  // module header: owner (group.user)

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SUserReadBE32
// Description:  Reads a big-endian long from a module header byte by byte (the host test runs
//               on a little-endian 64-bit machine).
// Parameter:    Q9_u32 addr                      address
// Return:       Q9_u32                           value
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_SUserReadBE32(Q9_u32 addr)
{
    volatile unsigned char *b = (volatile unsigned char *)addr;
    return ((Q9_u32)b[0] << 24) | ((Q9_u32)b[1] << 16) |
           ((Q9_u32)b[2] << 8) | (Q9_u32)b[3];
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSUser
// Description:  Q$SUser. Allowed when the process is user 0.0, when its primary module belongs
//               to 0.0, or when the new id is the owner of its primary module. A terminal
//               monitor that lowers itself to 1.0 and then starts a login program (both owned
//               by 0.0) needs the module cases.
// Parameter:    Q9_u32 desc                      process descriptor
//               Q9_u32 groupUser                 new group/user
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcSUser(Q9_u32 desc, Q9_u32 groupUser, Q9_u16 *outError)
{
    *outError = 0;

    if (desc == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }

    if (Q9M_GetU32(desc + Q9M_PROCDESC_USER_OFF) != 0UL) {
        Q9_u32 mod = Q9M_GetU32(desc + Q9M_PROCDESC_MODHDR_OFF);
        Q9_u32 owner;

        if (mod == 0UL) {
            *outError = Q9M_E_PERMIT;
            return 0;
        }
        owner = Q9M_SUserReadBE32(mod + Q9M_MH_OWNER_OFF);
        if (owner != 0UL && owner != groupUser) {
            *outError = Q9M_E_PERMIT;
            return 0;
        }
    }

    Q9M_SetU32(desc + Q9M_PROCDESC_USER_OFF, groupUser);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSUserImpl
// Description:  Bridge for Q$SUser. The result cells are 32 bits wide and the assembler reads
//               their low word ("+2"); a 16-bit write would hit the high word.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSUserImpl(void)
{
    Q9_u16 err = 0;

    if (Q9M_ProcSUser(Q9M_GetU32(Q9_D_PROC),
                      Q9M_GetU32(Q9M_SUSER_SCRATCH_GROUPUSER),
                      &err)) {
        Q9M_SetU32(Q9M_SUSER_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_SUSER_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_SUSER_SCRATCH_SUCCESS, 0UL);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcCpyMem
// Description:  Q$CpyMem copies memory of another process. The kernel has no separate address
//               spaces yet (flat memory, no MMU tables), so no address translation is needed;
//               only the process id is checked; id 0 is the system (kernel memory, module
//               directory), as on OS-9. With separate address spaces the translation belongs
//               here. Source and target are separate, so a plain forward copy is used.
// Parameter:    Q9_u16 pid                       owner of the source memory
//               Q9_u32 count                     bytes
//               Q9_u32 srcAddr                   source (in the other process)
//               Q9_u32 dstAddr                   own buffer
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcCpyMem(Q9_u16 pid, Q9_u32 count, Q9_u32 srcAddr, Q9_u32 dstAddr,
                   Q9_u16 *outError)
{
    volatile unsigned char       *dst;
    const volatile unsigned char *src;
    Q9_u32 i;

    *outError = 0;

    if (pid != Q9M_CPYMEM_SYSTEM_PID && Q9M_ProcLookup(pid) == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }

    if (count == 0)
        return 1;

    if (srcAddr == 0 || dstAddr == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }

    src = (const volatile unsigned char *)srcAddr;
    dst = (volatile unsigned char *)dstAddr;
    for (i = 0; i < count; ++i)
        dst[i] = src[i];

    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysCpyMemImpl
// Description:  Bridge for Q$CpyMem (32-bit result cells, see Q9M_SysSUserImpl).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysCpyMemImpl(void)
{
    Q9_u16 err = 0;

    if (Q9M_ProcCpyMem((Q9_u16)Q9M_GetU32(Q9M_CPYMEM_SCRATCH_PID),
                       Q9M_GetU32(Q9M_CPYMEM_SCRATCH_COUNT),
                       Q9M_GetU32(Q9M_CPYMEM_SCRATCH_SRC),
                       Q9M_GetU32(Q9M_CPYMEM_SCRATCH_DST),
                       &err)) {
        Q9M_SetU32(Q9M_CPYMEM_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_CPYMEM_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_CPYMEM_SCRATCH_SUCCESS, 0UL);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcGPrDsc
// Description:  Q$GPrDsc: copy of a process descriptor (read only). Never more than one
//               descriptor is copied; behind it is the next pool slot.
// Parameter:    Q9_u16 pid                       process id
//               Q9_u32 count                     bytes wanted
//               Q9_u32 bufAddr                   buffer
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcGPrDsc(Q9_u16 pid, Q9_u32 count, Q9_u32 bufAddr, Q9_u16 *outError)
{
    Q9_u32 desc = Q9M_ProcLookup(pid);
    const volatile Q9_u8 *src;
    volatile Q9_u8 *dst;
    Q9_u32 i;

    *outError = 0;

    if (desc == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }
    if (bufAddr == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }

    if (count > Q9M_PROCDESC_SIZE)
        count = Q9M_PROCDESC_SIZE;

    src = (const volatile Q9_u8 *)desc;
    dst = (volatile Q9_u8 *)bufAddr;
    for (i = 0; i < count; ++i)
        dst[i] = src[i];

    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysGPrDscImpl
// Description:  Bridge for Q$GPrDsc.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysGPrDscImpl(void)
{
    Q9_u16 err = 0;

    if (Q9M_ProcGPrDsc((Q9_u16)Q9M_GetU32(Q9M_GPRDSC_SCRATCH_PID),
                       Q9M_GetU32(Q9M_GPRDSC_SCRATCH_COUNT),
                       Q9M_GetU32(Q9M_GPRDSC_SCRATCH_BUF),
                       &err)) {
        Q9M_SetU32(Q9M_GPRDSC_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_GPRDSC_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_GPRDSC_SCRATCH_SUCCESS, 0UL);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcAProc
// Description:  Q$AProc: puts a process into the active queue with age = priority
//               (Q9M_SchedInsert); the others age at the next tick anyway, so there is no extra
//               aging round here. Only a used pool slot with a saved stack may be queued: a
//               cleared descriptor (fresh from Q$AllPrc) would make the scheduler switch to
//               address 0 and fail with a format error at a later time slice, far from the
//               cause. A process gets its stack and frame from Q$Fork/Q9M_ProcCreate.
// Parameter:    Q9_u32 desc                      process descriptor
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcAProc(Q9_u32 desc, Q9_u16 *outError)
{
    *outError = 0;

    if (desc == 0 || Q9M_ProcIdForDesc(desc) == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }

    if (Q9M_GetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF) == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }

    Q9M_SchedInsert(desc);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysAProcImpl
// Description:  Bridge for Q$AProc. A higher priority than the current process marks an
//               immediate switch; the assembler side saves the running frame and completes the
//               switch after the return from C. Inside a manager service the switch waits for
//               the first tick after the service (system state is not preempted).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysAProcImpl(void)
{
    Q9_u16 err = 0;
    Q9_u32 desc = Q9M_GetU32(Q9M_APROC_SCRATCH_DESC);

    Q9M_SetU32(Q9M_APROC_SCRATCH_PREEMPT, 0UL);
    if (Q9M_ProcAProc(desc, &err)) {
        Q9_u32 current = Q9M_GetU32(Q9_D_PROC);
        if (current != 0 && current != desc &&
            Q9M_GetU8(desc + Q9M_PROCDESC_PRIORITY_OFF) >
            Q9M_GetU8(current + Q9M_PROCDESC_PRIORITY_OFF) &&
            !Q9M_SchedHoldSwitch(current))   // inside a manager service: next tick after it
            Q9M_SetU32(Q9M_APROC_SCRATCH_PREEMPT, 1UL);
        Q9M_SetU32(Q9M_APROC_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_APROC_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_APROC_SCRATCH_SUCCESS, 0UL);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcGPrDBT
// Description:  Q$GPrDBT: table of pointers to the process descriptors (index = process id - 1,
//               0 for a free slot). The pool itself is the directory, so the table is built
//               from it at the call; there is no second structure to keep in step. Entries are
//               4 bytes, big endian, and only whole entries are copied.
// Parameter:    Q9_u32 bufAddr                   buffer
//               Q9_u32 maxBytes                  buffer size
// Return:       Q9_u32                           bytes copied
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcGPrDBT(Q9_u32 bufAddr, Q9_u32 maxBytes)
{
    Q9_u32 base  = Q9M_GetU32(Q9M_PROCPOOL_BASE_ADDR);
    Q9_u32 count = Q9M_GetU32(Q9M_PROCPOOL_COUNT_ADDR);
    Q9_u32 written = 0;
    Q9_u32 i;

    if (bufAddr == 0 || base == 0)
        return 0;

    for (i = 0; i < count && written + 4UL <= maxBytes; ++i) {
        Q9_u32 desc = base + i * Q9M_PROCDESC_SIZE;
        Q9_u32 entry = Q9M_ProcIsAllocated(desc) ? desc : 0UL;
        volatile Q9_u8 *dst = (volatile Q9_u8 *)(bufAddr + written);

        dst[0] = (Q9_u8)((entry >> 24) & 0xFFUL);
        dst[1] = (Q9_u8)((entry >> 16) & 0xFFUL);
        dst[2] = (Q9_u8)((entry >> 8) & 0xFFUL);
        dst[3] = (Q9_u8)(entry & 0xFFUL);
        written += 4UL;
    }

    return written;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysGPrDBTImpl
// Description:  Bridge for Q$GPrDBT.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysGPrDBTImpl(void)
{
    Q9M_SetU32(Q9M_GPRDBT_SCRATCH_COUNT,
               Q9M_ProcGPrDBT(Q9M_GetU32(Q9M_GPRDBT_SCRATCH_BUF),
                              Q9M_GetU32(Q9M_GPRDBT_SCRATCH_COUNT)));
}
