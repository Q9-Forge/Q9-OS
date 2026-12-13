//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_procapi.c
//
// Description:  Host test of q9m68k_procapi.c (process lookup, Q$GProcP, Q$ID, Q$SPrior, Q$SUser,
//               Q$CpyMem, Q$GPrDsc, Q$AProc, Q$GPrDBT).
// Owner:        cla / afoe
// Version:      0.13
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-26| 0.11| Q$AProc inside a manager service                                         | cla
// 26-11-27| 0.12| Buffers for the $2000 descriptor                                         | cla
// 26-12-13| 0.13| Q$CpyMem with process id 0 (system memory)                              | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <string.h>

static unsigned char g_globals[0x600];
// Four pool slots; must be >= 4 * Q9M_PROCDESC_SIZE. The constant comes with the include below,
// so a generous literal here plus a compile time check right after the include.
static unsigned char g_pool[4 * 0x2000];
// Larger than a descriptor, to prove the length limit of Q$GPrDsc.
static unsigned char g_bigBuf[0x2000 + 16];

// Q9_u32 fields need separate distances on the 64-bit host.
#define Q9_D_PROC                    ((unsigned long)(g_globals + 0x000))
#define Q9M_PROCPOOL_BASE_ADDR       ((unsigned long)(g_globals + 0x020))
#define Q9M_PROCPOOL_COUNT_ADDR      ((unsigned long)(g_globals + 0x040))
#define Q9M_GPROCP_SCRATCH_PID       ((unsigned long)(g_globals + 0x080))
#define Q9M_GPROCP_SCRATCH_DESC      ((unsigned long)(g_globals + 0x0A0))
#define Q9M_GPROCP_SCRATCH_ERROR     ((unsigned long)(g_globals + 0x0C0))
#define Q9M_GPROCP_SCRATCH_SUCCESS   ((unsigned long)(g_globals + 0x0E0))
#define Q9M_ID_SCRATCH_PID           ((unsigned long)(g_globals + 0x100))
#define Q9M_ID_SCRATCH_GROUPUSER     ((unsigned long)(g_globals + 0x120))
#define Q9M_ID_SCRATCH_PRIORITY      ((unsigned long)(g_globals + 0x140))
#define Q9M_ID_SCRATCH_ERROR          ((unsigned long)(g_globals + 0x160))
#define Q9M_ID_SCRATCH_SUCCESS        ((unsigned long)(g_globals + 0x180))
#define Q9M_SPRIOR_SCRATCH_PID        ((unsigned long)(g_globals + 0x1A0))
#define Q9M_SPRIOR_SCRATCH_PRIORITY   ((unsigned long)(g_globals + 0x1C0))
#define Q9M_SPRIOR_SCRATCH_ERROR      ((unsigned long)(g_globals + 0x1E0))
#define Q9M_SPRIOR_SCRATCH_SUCCESS    ((unsigned long)(g_globals + 0x200))
#define Q9M_SUSER_SCRATCH_GROUPUSER   ((unsigned long)(g_globals + 0x220))
#define Q9M_SUSER_SCRATCH_ERROR       ((unsigned long)(g_globals + 0x240))
#define Q9M_SUSER_SCRATCH_SUCCESS     ((unsigned long)(g_globals + 0x260))
#define Q9M_CPYMEM_SCRATCH_PID        ((unsigned long)(g_globals + 0x280))
#define Q9M_CPYMEM_SCRATCH_COUNT      ((unsigned long)(g_globals + 0x2A0))
#define Q9M_CPYMEM_SCRATCH_SRC        ((unsigned long)(g_globals + 0x2C0))
#define Q9M_CPYMEM_SCRATCH_DST        ((unsigned long)(g_globals + 0x2E0))
#define Q9M_CPYMEM_SCRATCH_ERROR      ((unsigned long)(g_globals + 0x300))
#define Q9M_CPYMEM_SCRATCH_SUCCESS    ((unsigned long)(g_globals + 0x320))
#define Q9M_GPRDSC_SCRATCH_PID        ((unsigned long)(g_globals + 0x340))
#define Q9M_GPRDSC_SCRATCH_COUNT      ((unsigned long)(g_globals + 0x360))
#define Q9M_GPRDSC_SCRATCH_BUF        ((unsigned long)(g_globals + 0x380))
#define Q9M_GPRDSC_SCRATCH_ERROR      ((unsigned long)(g_globals + 0x3A0))
#define Q9M_GPRDSC_SCRATCH_SUCCESS    ((unsigned long)(g_globals + 0x3C0))
#define Q9M_APROC_SCRATCH_DESC        ((unsigned long)(g_globals + 0x400))
#define Q9M_APROC_SCRATCH_ERROR       ((unsigned long)(g_globals + 0x420))
#define Q9M_APROC_SCRATCH_SUCCESS     ((unsigned long)(g_globals + 0x440))
#define Q9M_APROC_SCRATCH_PREEMPT     ((unsigned long)(g_globals + 0x4A0))
#define Q9M_GPRDBT_SCRATCH_BUF        ((unsigned long)(g_globals + 0x460))
#define Q9M_GPRDBT_SCRATCH_COUNT      ((unsigned long)(g_globals + 0x480))
// The user field is 4 bytes at $14; Q9_u32 has 8 bytes here and would overwrite priority ($19)
// and age ($1A), so it is moved for this test only.
#define Q9M_PROCDESC_USER_OFF         0x300UL
#define Q9M_PROCDESC_MODHDR_OFF       0x340UL  // module cases of Q$SUser

// Q9M_SchedInsert lives in q9m68k_sched.c; a counting stub here: this test only checks THAT
// Q$AProc hands the right descriptor to the scheduler.
static int g_schedInsertCalls;
static unsigned long g_schedInsertLast;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedInsert
// Description:  Stub: counts insertions.
// Parameter:    unsigned long desc
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SchedInsert(unsigned long desc)
{
    g_schedInsertCalls++;
    g_schedInsertLast = desc;
}
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedHoldSwitch
// Description:  Stub: returns g_schedHold (1 = the running process is inside a manager service).
// Parameter:    unsigned long current
// Return:       int
//-------------------------------------------------------------------------------------------------
static int g_schedHold;
int Q9M_SchedHoldSwitch(unsigned long current)
{
    (void)current;
    return g_schedHold;
}
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedSetPriority
// Description:  Stub: stores the priority byte.
// Parameter:    unsigned long desc
//               unsigned short priority
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SchedSetPriority(unsigned long desc, unsigned short priority)
{
    *(unsigned char *)(desc + 0x19UL) = (unsigned char)(priority & 0xFFU);
}

#include "q9m68k_procapi.c"

// Couples the fake pool to the real descriptor size: the build breaks (negative array size)
// if Q9M_PROCDESC_SIZE outgrows the reserved quarter.
typedef char Q9M_TestPoolFitsFourSlots[
    (sizeof(g_pool) >= 4 * Q9M_PROCDESC_SIZE) ? 1 : -1];

static int failures;

//-------------------------------------------------------------------------------------------------
// Function:     check
// Description:  Compares a result with the expected value and counts failures.
// Parameter:    const char *label
//               Q9_u32 got
//               Q9_u32 want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void check(const char *label, Q9_u32 got, Q9_u32 want)
{
    if (got == want)
        printf("[OK]   %-62s = %lu\n", label, (unsigned long)got);
    else {
        printf("[FAIL] %-62s = %lu (expected %lu)\n", label,
               (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9_u32 base = (Q9_u32)(unsigned long)g_pool;
    Q9_u32 first = base;
    Q9_u32 second = base + Q9M_PROCDESC_SIZE;
    Q9_u32 third = base + 2UL * Q9M_PROCDESC_SIZE;

    memset(g_bigBuf, 0xEE, sizeof(g_bigBuf));
    memset(g_globals, 0, sizeof(g_globals));
    memset(g_pool, 0, sizeof(g_pool));
    Q9M_SetU32(Q9M_PROCPOOL_BASE_ADDR, base);
    Q9M_SetU32(Q9M_PROCPOOL_COUNT_ADDR, 4);

    *(Q9_u8 *)(first + Q9M_PROCDESC_STATE_OFF) = Q9M_PROCDESC_STATE_ACTIVE;
    *(Q9_u8 *)(first + Q9M_PROCDESC_PRIORITY_OFF) = 5;
    *(Q9_u8 *)(second + Q9M_PROCDESC_STATE_OFF) = Q9M_PROCDESC_STATE_WAITING;
    *(Q9_u8 *)(second + Q9M_PROCDESC_PRIORITY_OFF) = 17;
    *(Q9_u8 *)(third + Q9M_PROCDESC_STATE_OFF) = Q9M_PROCDESC_STATE_ZOMBIE;

    check("PID 1 resolves to the first active slot", Q9M_ProcLookup(1), first);
    check("PID 2 accepts a waiting process", Q9M_ProcLookup(2), second);
    check("PID 3 accepts a zombie until reaped", Q9M_ProcLookup(3), third);
    check("PID 0 is refused", Q9M_ProcLookup(0), 0);
    check("PID outside the process pool is refused", Q9M_ProcLookup(5), 0);
    check("a free slot is not returned as a process", Q9M_ProcLookup(4), 0);
    // A process waiting on a semaphore (state p) is in use, else Q$AProc in Q$Sema(V) fails.
    *(Q9_u8 *)(base + 3UL * Q9M_PROCDESC_SIZE + Q9M_PROCDESC_STATE_OFF) = 'p';
    check("PID 4 accepts a process waiting on a semaphore (state p)",
          Q9M_ProcLookup(4), base + 3UL * Q9M_PROCDESC_SIZE);
    *(Q9_u8 *)(base + 3UL * Q9M_PROCDESC_SIZE + Q9M_PROCDESC_STATE_OFF) = 0;
    check("slot 2 gives the 1-based PID 2 again", Q9M_ProcIdForDesc(second), 2);
    check("a foreign pointer gives no PID", Q9M_ProcIdForDesc(base + 1), 0);

    Q9M_SetU16(Q9M_GPROCP_SCRATCH_PID, 2);
    Q9M_SysGProcPImpl();
    check("Q$GProcP bridge reports success", Q9M_GetU16(Q9M_GPROCP_SCRATCH_SUCCESS), 1);
    check("Q$GProcP bridge returns the descriptor", Q9M_GetU32(Q9M_GPROCP_SCRATCH_DESC), second);

    Q9M_SetU16(Q9M_GPROCP_SCRATCH_PID, 4);
    Q9M_SysGProcPImpl();
    check("Q$GProcP bridge reports a free slot as error", Q9M_GetU16(Q9M_GPROCP_SCRATCH_SUCCESS), 0);
    check("Q$GProcP bridge uses Q$PrcID", Q9M_GetU16(Q9M_GPROCP_SCRATCH_ERROR), Q9M_E_PRCID);

    Q9M_SetU32(Q9_D_PROC, first);
    Q9M_SysIDImpl();
    check("Q$ID bridge reports success", Q9M_GetU16(Q9M_ID_SCRATCH_SUCCESS), 1);
    check("Q$ID bridge returns the current PID", Q9M_GetU16(Q9M_ID_SCRATCH_PID), 1);
    check("Q$ID bridge returns group/user 0", Q9M_GetU32(Q9M_ID_SCRATCH_GROUPUSER), 0);
    check("Q$ID bridge returns the current priority", Q9M_GetU16(Q9M_ID_SCRATCH_PRIORITY), 5);

    Q9M_SetU32(Q9_D_PROC, 0);
    Q9M_SysIDImpl();
    check("Q$ID without a current process fails", Q9M_GetU16(Q9M_ID_SCRATCH_SUCCESS), 0);
    check("Q$ID without a current process uses Q$PrcID", Q9M_GetU16(Q9M_ID_SCRATCH_ERROR), Q9M_E_PRCID);

    // Q$SPrior (callcode $0D): valid PID -> new priority visible in the descriptor.
    Q9M_SetU16(Q9M_SPRIOR_SCRATCH_PID, 2);
    Q9M_SetU16(Q9M_SPRIOR_SCRATCH_PRIORITY, 42);
    Q9M_SysSPriorImpl();
    check("Q$SPrior bridge reports success", Q9M_GetU16(Q9M_SPRIOR_SCRATCH_SUCCESS), 1);
    check("Q$SPrior sets the new priority in the descriptor",
          (Q9_u32)Q9M_GetU8(second + Q9M_PROCDESC_PRIORITY_OFF), 42);

    // An invalid/free PID must report Q$PrcID, no descriptor touched.
    Q9M_SetU16(Q9M_SPRIOR_SCRATCH_PID, 4);
    Q9M_SetU16(Q9M_SPRIOR_SCRATCH_PRIORITY, 99);
    Q9M_SysSPriorImpl();
    check("Q$SPrior bridge reports a free slot as error", Q9M_GetU16(Q9M_SPRIOR_SCRATCH_SUCCESS), 0);
    check("Q$SPrior bridge uses Q$PrcID", Q9M_GetU16(Q9M_SPRIOR_SCRATCH_ERROR), Q9M_E_PRCID);

    // The priority is word wide (up to 65535); this kernel cuts it to one byte on purpose (see
    // Q9M_ProcSPrior).
    Q9M_SetU16(Q9M_SPRIOR_SCRATCH_PID, 1);
    Q9M_SetU16(Q9M_SPRIOR_SCRATCH_PRIORITY, 0x1234);
    Q9M_SysSPriorImpl();
    check("Q$SPrior bridge reports success despite a word priority", Q9M_GetU16(Q9M_SPRIOR_SCRATCH_SUCCESS), 1);
    check("Q$SPrior cuts the priority to one byte",
          (Q9_u32)Q9M_GetU8(first + Q9M_PROCDESC_PRIORITY_OFF), 0x34);

    // Q$SUser (callcode $1C): only user 0.0 may change its own id freely; afterwards the way back
    // is closed.
    {
        Q9_u16 err = 0xFFFF;

        Q9M_SetU32(first + Q9M_PROCDESC_USER_OFF, 0);
        check("Q$SUser as 0.0 is accepted",
              (Q9_u32)Q9M_ProcSUser(first, 0x00030007UL, &err), 1);
        check("Q$SUser stores group/user in the descriptor",
              Q9M_GetU32(first + Q9M_PROCDESC_USER_OFF), 0x00030007UL);

        err = 0;
        check("Q$SUser as non-0.0 is refused",
              (Q9_u32)Q9M_ProcSUser(first, 0, &err), 0);
        check("Q$SUser reports Q$Permit", (Q9_u32)err, Q9M_E_PERMIT);
        check("Q$SUser leaves the id unchanged on refusal",
              Q9M_GetU32(first + Q9M_PROCDESC_USER_OFF), 0x00030007UL);

        err = 0;
        check("Q$SUser without a current process fails",
              (Q9_u32)Q9M_ProcSUser(0, 1, &err), 0);
        check("Q$SUser without a current process reports Q$PrcID", (Q9_u32)err, Q9M_E_PRCID);

        // Module cases: a primary module owned by 0.0 may change freely (tsmon -> login), any
        // other one only to its own owner.
        {
            static unsigned char modhdr[16];
            Q9_u32 m = (Q9_u32)(unsigned long)modhdr;

            Q9M_SetU32(first + Q9M_PROCDESC_MODHDR_OFF, m);
            memset(modhdr, 0, sizeof modhdr);  // module owner = 0.0
            Q9M_SetU32(first + Q9M_PROCDESC_USER_OFF, 0x00010000UL);
            err = 0;
            check("Q$SUser: module of 0.0 may go back from 1.0 to 0.0",
                  (Q9_u32)Q9M_ProcSUser(first, 0, &err), 1);
            modhdr[8] = 0x00; modhdr[9] = 0x05; modhdr[10] = 0x00; modhdr[11] = 0x02; /* 5.2 */
            Q9M_SetU32(first + Q9M_PROCDESC_USER_OFF, 0x00010000UL);
            check("Q$SUser: a foreign module may change to its owner",
                  (Q9_u32)Q9M_ProcSUser(first, 0x00050002UL, &err), 1);
            Q9M_SetU32(first + Q9M_PROCDESC_USER_OFF, 0x00010000UL);
            err = 0;
            check("Q$SUser: a foreign module may not change to other ids",
                  (Q9_u32)Q9M_ProcSUser(first, 0x00050003UL, &err), 0);
            check("Q$SUser: reports Q$Permit", (Q9_u32)err, Q9M_E_PERMIT);
            Q9M_SetU32(first + Q9M_PROCDESC_MODHDR_OFF, 0);
            Q9M_SetU32(first + Q9M_PROCDESC_USER_OFF, 0x00030007UL);  // state for the Q$ID check below
        }

        // Q$ID must return the real field now, no longer a fixed 0.
        Q9M_SetU32(Q9_D_PROC, first);
        Q9M_SysIDImpl();
        check("Q$ID returns the group/user set by Q$SUser",
              Q9M_GetU32(Q9M_ID_SCRATCH_GROUPUSER), 0x00030007UL);

        Q9M_SetU32(first + Q9M_PROCDESC_USER_OFF, 0);
    }

    // Q$CpyMem (callcode $1B): check the PID, then copy.
    {
        static unsigned char srcBuf[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
        static unsigned char dstBuf[8];
        Q9_u16 err = 0xFFFF;

        memset(dstBuf, 0, sizeof(dstBuf));
        check("Q$CpyMem with a valid PID reports success",
              (Q9_u32)Q9M_ProcCpyMem(1, 4, (Q9_u32)(unsigned long)srcBuf,
                                     (Q9_u32)(unsigned long)dstBuf, &err), 1);
        check("Q$CpyMem copies exactly the requested byte count",
              (Q9_u32)dstBuf[3], 4);
        check("Q$CpyMem leaves the byte behind untouched", (Q9_u32)dstBuf[4], 0);

        err = 0;
        memset(dstBuf, 0, sizeof(dstBuf));
        check("Q$CpyMem with a free PID fails",
              (Q9_u32)Q9M_ProcCpyMem(4, 4, (Q9_u32)(unsigned long)srcBuf,
                                     (Q9_u32)(unsigned long)dstBuf, &err), 0);
        check("Q$CpyMem reports Q$PrcID", (Q9_u32)err, Q9M_E_PRCID);
        check("Q$CpyMem copies nothing for a refused PID", (Q9_u32)dstBuf[0], 0);

        err = 0xFFFF;
        memset(dstBuf, 0, sizeof(dstBuf));
        check("Q$CpyMem from system memory (process id 0) succeeds",
              (Q9_u32)Q9M_ProcCpyMem(0, 2, (Q9_u32)(unsigned long)srcBuf,
                                     (Q9_u32)(unsigned long)dstBuf, &err), 1);
        check("Q$CpyMem from system memory copies", (Q9_u32)dstBuf[1], 2);
        check("Q$CpyMem from system memory reports no error", (Q9_u32)err, 0);

        err = 0xFFFF;
        check("Q$CpyMem with length 0 is a valid no-op",
              (Q9_u32)Q9M_ProcCpyMem(1, 0, 0, 0, &err), 1);
        check("Q$CpyMem reports no error for it", (Q9_u32)err, 0);
    }

    // The scratch bridges: the assembler reads success and error as the low word of a 32-bit
    // cell ("+2"), so the C side MUST write them in full width (a SetU16 would hit the high word
    // and every call would look like a failure).
    {
        static unsigned char srcBuf[4] = { 'Q', '9', 'O', 'S' };
        static unsigned char dstBuf[4];

        Q9M_SetU32(first + Q9M_PROCDESC_USER_OFF, 0);
        Q9M_SetU32(Q9_D_PROC, first);
        Q9M_SetU32(Q9M_SUSER_SCRATCH_GROUPUSER, 0x00010002UL);
        Q9M_SysSUserImpl();
        check("Q$SUser bridge reports success in full cell width",
              Q9M_GetU32(Q9M_SUSER_SCRATCH_SUCCESS), 1);
        check("Q$SUser bridge really set the id",
              Q9M_GetU32(first + Q9M_PROCDESC_USER_OFF), 0x00010002UL);

        Q9M_SysSUserImpl();  // no longer 0.0 now
        check("Q$SUser bridge reports the second try as failure",
              Q9M_GetU32(Q9M_SUSER_SCRATCH_SUCCESS), 0);
        check("Q$SUser bridge stores Q$Permit in full cell width",
              Q9M_GetU32(Q9M_SUSER_SCRATCH_ERROR), Q9M_E_PERMIT);
        Q9M_SetU32(first + Q9M_PROCDESC_USER_OFF, 0);

        memset(dstBuf, 0, sizeof(dstBuf));
        Q9M_SetU32(Q9M_CPYMEM_SCRATCH_PID, 1);
        Q9M_SetU32(Q9M_CPYMEM_SCRATCH_COUNT, 4);
        Q9M_SetU32(Q9M_CPYMEM_SCRATCH_SRC, (Q9_u32)(unsigned long)srcBuf);
        Q9M_SetU32(Q9M_CPYMEM_SCRATCH_DST, (Q9_u32)(unsigned long)dstBuf);
        Q9M_SysCpyMemImpl();
        check("Q$CpyMem bridge reports success in full cell width",
              Q9M_GetU32(Q9M_CPYMEM_SCRATCH_SUCCESS), 1);
        check("Q$CpyMem bridge really copied", (Q9_u32)dstBuf[3], 'S');

        Q9M_SetU32(Q9M_CPYMEM_SCRATCH_PID, 4);  // free slot
        Q9M_SysCpyMemImpl();
        check("Q$CpyMem bridge reports a free PID as failure",
              Q9M_GetU32(Q9M_CPYMEM_SCRATCH_SUCCESS), 0);
        check("Q$CpyMem bridge stores Q$PrcID in full cell width",
              Q9M_GetU32(Q9M_CPYMEM_SCRATCH_ERROR), Q9M_E_PRCID);
    }

    // Q$GPrDsc (callcode $18): reads a descriptor out, never changes it and never copies beyond
    // its size.
    {
        static unsigned char buf[64];
        Q9_u16 err;
        unsigned i;

        for (i = 0; i < sizeof(buf); ++i)
            buf[i] = 0xEE;
        *(Q9_u8 *)(second + 0) = 0x5A;
        *(Q9_u8 *)(second + 1) = 0xA5;

        err = 0xFFFF;
        check("Q$GPrDsc with a valid PID reports success",
              (Q9_u32)Q9M_ProcGPrDsc(2, 2, (Q9_u32)(unsigned long)buf, &err), 1);
        check("Q$GPrDsc copies the first descriptor byte", (Q9_u32)buf[0], 0x5A);
        check("Q$GPrDsc copies the second descriptor byte", (Q9_u32)buf[1], 0xA5);
        check("Q$GPrDsc copies no byte too many", (Q9_u32)buf[2], 0xEE);

        err = 0;
        check("Q$GPrDsc with a free PID fails",
              (Q9_u32)Q9M_ProcGPrDsc(4, 2, (Q9_u32)(unsigned long)buf, &err), 0);
        check("Q$GPrDsc reports Q$PrcID", (Q9_u32)err, Q9M_E_PRCID);

        err = 0;
        check("Q$GPrDsc with a null buffer fails",
              (Q9_u32)Q9M_ProcGPrDsc(2, 2, 0, &err), 0);

        // Never copied beyond the descriptor size: everything behind belongs to the next slot.
        err = 0xFFFF;
        check("Q$GPrDsc limits a too large request",
              (Q9_u32)Q9M_ProcGPrDsc(2, 0xFFFFUL, (Q9_u32)(unsigned long)g_bigBuf, &err), 1);
        check("Q$GPrDsc leaves the byte behind the descriptor untouched",
              (Q9_u32)g_bigBuf[Q9M_PROCDESC_SIZE], 0xEE);

        // The bridge writes success/error in full cell width.
        Q9M_SetU32(Q9M_GPRDSC_SCRATCH_PID, 2);
        Q9M_SetU32(Q9M_GPRDSC_SCRATCH_COUNT, 2);
        Q9M_SetU32(Q9M_GPRDSC_SCRATCH_BUF, (Q9_u32)(unsigned long)buf);
        Q9M_SysGPrDscImpl();
        check("Q$GPrDsc bridge reports success in full cell width",
              Q9M_GetU32(Q9M_GPRDSC_SCRATCH_SUCCESS), 1);

        Q9M_SetU32(Q9M_GPRDSC_SCRATCH_PID, 4);
        Q9M_SysGPrDscImpl();
        check("Q$GPrDsc bridge reports a free PID as failure",
              Q9M_GetU32(Q9M_GPRDSC_SCRATCH_SUCCESS), 0);
        check("Q$GPrDsc bridge stores Q$PrcID in full cell width",
              Q9M_GetU32(Q9M_GPRDSC_SCRATCH_ERROR), Q9M_E_PRCID);
    }

    // Q$AProc (callcode $2C): hands to the scheduler, but only a descriptor that really belongs
    // to a slot in use.
    {
        Q9_u16 err;

        g_schedInsertCalls = 0;
        g_schedInsertLast = 0;
        // A runnable process has a saved stack; without it the scheduler would switch to address 0.
        Q9M_SetU32(second + Q9M_PROCDESC_SAVEDSP_OFF, 0x2000UL);
        err = 0xFFFF;
        check("Q$AProc accepts a used, runnable descriptor",
              (Q9_u32)Q9M_ProcAProc(second, &err), 1);
        check("Q$AProc passes on exactly this descriptor",
              (Q9_u32)g_schedInsertLast, second);
        check("Q$AProc calls the scheduler exactly once", (Q9_u32)g_schedInsertCalls, 1);
        check("Q$AProc reports no error", (Q9_u32)err, 0);

        err = 0;
        check("Q$AProc refuses the null pointer",
              (Q9_u32)Q9M_ProcAProc(0, &err), 0);
        check("Q$AProc reports Q$PrcID", (Q9_u32)err, Q9M_E_PRCID);

        // A pointer not pointing to a used pool slot must not go into the ready queue (it would
        // link the queue into free memory).
        err = 0;
        check("Q$AProc refuses a pointer outside the pool",
              (Q9_u32)Q9M_ProcAProc(base + 1UL, &err), 0);
        check("Q$AProc refuses a free slot",
              (Q9_u32)Q9M_ProcAProc(base + 3UL * Q9M_PROCDESC_SIZE, &err), 0);
        check("Q$AProc never called the scheduler again",
              (Q9_u32)g_schedInsertCalls, 1);

        // A used but not yet runnable descriptor (saved SP 0, as Q$AllPrc returns it) must NOT go
        // into the ready queue, else the scheduler switches to address 0 at the next tick.
        Q9M_SetU32(third + Q9M_PROCDESC_SAVEDSP_OFF, 0);
        err = 0;
        check("Q$AProc refuses a descriptor without saved stack",
              (Q9_u32)Q9M_ProcAProc(third, &err), 0);
        check("Q$AProc reports Q$PrcID for it too", (Q9_u32)err, Q9M_E_PRCID);
        check("Q$AProc did not call the scheduler for it",
              (Q9_u32)g_schedInsertCalls, 1);

        // Bridge: full cell width.
        Q9M_SetU32(Q9M_APROC_SCRATCH_DESC, second);
        Q9M_SysAProcImpl();
        check("Q$AProc bridge reports success in full cell width",
              Q9M_GetU32(Q9M_APROC_SCRATCH_SUCCESS), 1);
        // Higher priority than the running process: switch at once, unless the running process
        // is inside a manager service (system state is not preempted).
        Q9M_SetU32(Q9_D_PROC, first);
        *(Q9_u8 *)(first + Q9M_PROCDESC_PRIORITY_OFF) = 10;
        *(Q9_u8 *)(second + Q9M_PROCDESC_PRIORITY_OFF) = 20;
        Q9M_SetU32(Q9M_APROC_SCRATCH_DESC, second);
        Q9M_SysAProcImpl();
        check("Q$AProc bridge: higher priority switches at once",
              Q9M_GetU32(Q9M_APROC_SCRATCH_PREEMPT), 1);
        g_schedHold = 1;
        Q9M_SysAProcImpl();
        check("Q$AProc bridge: no immediate switch inside a manager service",
              Q9M_GetU32(Q9M_APROC_SCRATCH_PREEMPT), 0);
        check("... the process is queued all the same",
              Q9M_GetU32(Q9M_APROC_SCRATCH_SUCCESS), 1);
        g_schedHold = 0;
        Q9M_SetU32(Q9_D_PROC, 0);
        Q9M_SetU32(Q9M_APROC_SCRATCH_DESC, 0);
        Q9M_SysAProcImpl();
        check("Q$AProc bridge reports the null pointer as failure",
              Q9M_GetU32(Q9M_APROC_SCRATCH_SUCCESS), 0);
        check("Q$AProc bridge stores Q$PrcID in full cell width",
              Q9M_GetU32(Q9M_APROC_SCRATCH_ERROR), Q9M_E_PRCID);
    }

    // Q$GPrDBT (callcode $1F): pointer table of the pool, one entry per slot, 0 for a free one,
    // always 4 bytes per entry (also on this host).
    {
        static unsigned char buf[64];
        Q9_u32 copied;
        unsigned i;

        for (i = 0; i < sizeof(buf); ++i)
            buf[i] = 0xEE;

        copied = Q9M_ProcGPrDBT((Q9_u32)(unsigned long)buf, sizeof(buf));
        check("Q$GPrDBT returns one entry per pool slot", copied, 4UL * 4UL);

        // Slot 4 is free (see setup above) and must appear as 0.
        check("Q$GPrDBT enters the free slot as 0",
              (Q9_u32)((buf[12] << 24) | (buf[13] << 16) | (buf[14] << 8) | buf[15]), 0UL);
        // Used slots carry the low 32 bits of their address.
        check("Q$GPrDBT enters the first used slot",
              (Q9_u32)((buf[0] << 24) | (buf[1] << 16) | (buf[2] << 8) | buf[3]),
              first & 0xFFFFFFFFUL);

        copied = Q9M_ProcGPrDBT((Q9_u32)(unsigned long)buf, 6);
        check("Q$GPrDBT cuts to whole entries", copied, 4UL);
        copied = Q9M_ProcGPrDBT((Q9_u32)(unsigned long)buf, 0);
        check("Q$GPrDBT with buffer size 0 copies nothing", copied, 0UL);
        copied = Q9M_ProcGPrDBT(0, sizeof(buf));
        check("Q$GPrDBT with a null buffer copies nothing", copied, 0UL);

        Q9M_SetU32(Q9M_GPRDBT_SCRATCH_BUF, (Q9_u32)(unsigned long)buf);
        Q9M_SetU32(Q9M_GPRDBT_SCRATCH_COUNT, sizeof(buf));
        Q9M_SysGPrDBTImpl();
        check("Q$GPrDBT bridge stores the byte count in the cell",
              Q9M_GetU32(Q9M_GPRDBT_SCRATCH_COUNT), 16UL);
    }

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
