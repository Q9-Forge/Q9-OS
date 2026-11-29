//-------------------------------------------------------------------------------------------------
// File:         q9m68k_cinit.c
//
// Description:  C start of the kernel after the assembler entry (Q9M_Entry, q9m68k_entry.a):
//               empty queues, arena, exception table, MMU gate, init module, kernel tables,
//               module directory, service dispatch tables, first processes, scheduler start.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-27| 0.11| Clears the system-state manager routine table                            | cla
// 26-11-28| 0.12| Init module length to the table setup; warning for a too small stack     | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// - The system globals start at address 0 in this kernel, so the offsets of q9m68k_sysglob.h are
//   absolute addresses (plain pointer casts, no A6-relative access).
// - Classic C types (unsigned long/short/char) instead of stdint.h: not every target compiler
//   provides it.
// - If Q9M_CInit returns, the halt loop of Q9M_Entry catches it. A failed stage is latched in
//   Q9M_BOOT_STATUS_ADDR so the emulator can show it.
// - The module directory size comes from the init module, so the tables can only be built
//   after the init module has been found.

#include "q9m68k_sysglob.h"
#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned char  Q9_u8;

// These arrays live in the C data section; the assembler exception path reaches them through
// fixed pointer cells (no cross-section PC-relative references).
extern Q9_u32 Q9M_FIRQHandlers[];
extern Q9_u32 Q9M_FIRQStatics[];

extern const Q9_u8 *Q9M_FindModuleByName(const Q9_u8 *regionList, const char *targetName, Q9_u32 *outAvailableLen);
extern Q9_u32 Q9M_GetCpuCount(const Q9_u8 *initModAddr, Q9_u32 availableLen);
extern void Q9M_ArenaInit(Q9_u32 freeBase, Q9_u32 freeSize);
extern void Q9M_FreeMem(Q9_u32 addr, Q9_u32 size);   // q9m68k_arena.c

// The diagnosis cells and the trap race ring of the dispatcher (q9m68k_entry.a: Q9M_ExcInfo_* at
// $144020, Q9M_RaceRingBase $1440C0 with 8192 entries of 8 bytes, its index cell $1540C0 and the
// trace cells up to $1541BB) are at fixed addresses in upper RAM. The arena must leave them out:
// otherwise every trap overwrote free list nodes once the heap reached them.
#define Q9M_RACERING_LO 0x144000UL   // start of the fixed diagnosis cells
#define Q9M_RACERING_HI 0x1541C0UL   // end of the trace cells

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ArenaInitSkipRing
// Description:  Enters the free RAM into the arena, without the fixed diagnosis area.
// Parameter:    Q9_u32 freeBase                  start of the free RAM
//               Q9_u32 top                       end of the free RAM
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ArenaInitSkipRing(Q9_u32 freeBase, Q9_u32 top)
{
    int haveLow = 0;

    if (top <= Q9M_RACERING_LO || freeBase >= Q9M_RACERING_HI) {
        Q9M_ArenaInit(freeBase, top - freeBase);          // no overlap
        return;
    }
    if (freeBase + 16UL <= Q9M_RACERING_LO) {              // part below the ring
        Q9M_ArenaInit(freeBase, Q9M_RACERING_LO - freeBase);
        haveLow = 1;
    }
    if (top >= Q9M_RACERING_HI + 16UL) {                   // part above the ring
        if (haveLow)
            Q9M_FreeMem(Q9M_RACERING_HI, top - Q9M_RACERING_HI);
        else
            Q9M_ArenaInit(Q9M_RACERING_HI, top - Q9M_RACERING_HI);
    }
}
extern Q9_u32 Q9M_BuildExcTable(void);
extern int Q9M_MmuInit(void);                // q9m68k_mmu.c: flat/MMU gate
extern Q9_u32 Q9M_SetupTables(const Q9_u8 *initMod, Q9_u32 initLen);
extern void Q9M_DiagSysStkWarn(void);
extern Q9_u32 Q9M_ProcCreate(Q9_u32 entryPC, Q9_u8 priority);  // q9m68k_firstproc.c
extern Q9_u32 Q9M_ProcCreateIdle(Q9_u32 entryPC);  // q9m68k_firstproc.c: permanent idle descriptor
extern Q9_u32 Q9M_SchedFirstPick(void);    // q9m68k_sched.c: picks and sets the current process
extern void   Q9M_SchedRun(void);          // q9m68k_entry.a, does not return
extern void   Q9M_TimerActivate(void);     // q9m68k_entry.a: board timer (level 6, autovector 30)
extern void   Q9M_IdleProcLoop(void);      // q9m68k_entry.a: "bra self", target of the idle descriptor
#ifdef Q9M_DEBUG
extern void   Q9M_TestProcA(void);         // q9m68k_entry.a: test process A
extern void   Q9M_TestProcB(void);         // q9m68k_entry.a: test process B
extern void   Q9M_StartupProc(void);       // q9m68k_entry.a: small start-up test
#endif
extern void   Q9M_SysStartProc(void);      // q9m68k_entry.a: real start process (I/O manager, chain to the start module)
extern Q9_u32 Q9M_ModDirPopulateFromBootList(const Q9_u8 *bootList); // q9m68k_moddir.c
// Service entries in q9m68k_entry.a (callcode in brackets)
extern void   Q9M_SysFLink(void);    // Q$Link ($00)
extern void   Q9M_SysFUnLink(void);  // Q$UnLink ($02)
extern void   Q9M_SysFFork(void);    // Q$Fork ($03)
extern void   Q9M_SysDFork(void);    // Q$DFork ($22)
extern void   Q9M_SysDForkImpl(void); // q9m68k_firstproc.c, Q$DFork bridge
extern void   Q9M_SysDExit(void);     // Q$DExit ($24)
extern void   Q9M_SysDExitImpl(void); // q9m68k_procend.c, Q$DExit bridge
extern void   Q9M_SysDExec(void);     // Q$DExec ($23)
extern void   Q9M_SysDExecImpl(void); // q9m68k_firstproc.c, Q$DExec bridge
extern void   Q9M_SysFWait(void);    // Q$Wait ($04)
extern void   Q9M_SysFExit(void);    // Q$Exit ($06)
extern void   Q9M_SysFSleep(void);   // Q$Sleep ($0A)
extern void   Q9M_SysFSRqMem(void);  // Q$SRqMem ($28)
extern void   Q9M_SysFSRtMem(void);  // Q$SRtMem ($29)
extern void   Q9M_SysFSSvc(void);    // Q$SSvc ($32)
extern void   Q9M_SysFGProcP(void);  // Q$GProcP ($37)
extern void   Q9M_SysFIOpen(void);   // Q$Open ($84)
extern void   Q9M_SysFIDup(void);    // Q$Dup ($82)
extern void   Q9M_SysFIWritLn(void); // Q$WritLn ($8C)
extern void   Q9M_SysFIWrite(void);  // Q$Write ($8A)
extern void   Q9M_SysFIRead(void);   // Q$Read ($89)
extern void   Q9M_SysFIReadLn(void); // Q$ReadLn ($8B)
extern void   Q9M_SysFIGetStt(void); // Q$GetStt ($8D)
extern void   Q9M_SysFISGetSt(void); // Q$SGetSt ($92)
extern void   Q9M_SysFISetStt(void); // Q$SetStt ($8E)
extern void   Q9M_SysFISeek(void);   // Q$Seek ($88)
extern void   Q9M_SysFIClose(void);  // Q$Close ($8F)
extern void   Q9M_SysFIChgDir(void); // Q$ChgDir ($86)
extern void   Q9M_SysFAllPD(void);   // Q$AllPD ($30)
extern void   Q9M_SysFIRQ(void);     // Q$IRQ ($2A)
extern void   Q9M_SysFFIRQ(void);    // Q$FIRQ ($61, system state only)
extern void   Q9M_SysFChkMem(void);  // Q$ChkMem ($58)
extern void   Q9M_SysFSysDbgUser(void); // Q$SysDbg ($52, user state)
extern void   Q9M_SysFSysDbg(void);  // Q$SysDbg ($52, system state)
extern void   Q9M_SysFPwrMan(void);  // Q$PwrMan ($66)
extern void   Q9M_SysFPermit(void);  // Q$Permit ($3A)
extern void   Q9M_SysFProtect(void); // Q$Protect ($3B)
extern void   Q9M_SysFAllTsk(void);  // Q$AllTsk ($3F)
extern void   Q9M_SysFDelTsk(void);  // Q$DelTsk ($40)
extern void   Q9M_SysFGSPUMp(void);  // Q$GSPUMp ($5B)
extern void   Q9M_SysFSend(void);    // Q$Send ($08)
extern void   Q9M_SysFPrsNam(void);  // Q$PrsNam ($10)
extern void   Q9M_SysFID(void);      // Q$ID ($0C)
extern void   Q9M_SysFSPrior(void);  // Q$SPrior ($0D)
extern void   Q9M_SysFCmpNam(void);  // Q$CmpNam ($11)
extern void   Q9M_SysFCpyMem(void);  // Q$CpyMem ($1B)
extern void   Q9M_SysFSUser(void);   // Q$SUser ($1C)
extern void   Q9M_SysFCRC(void);     // Q$CRC ($17)
extern void   Q9M_SysFUnLoad(void);  // Q$UnLoad ($1D)
extern void   Q9M_SysFFModul(void);  // Q$FModul ($4E)
extern void   Q9M_SysFMem(void);     // Q$Mem ($07)
extern void   Q9M_SysFSetCRC(void);  // Q$SetCRC ($26)
extern void   Q9M_SysFGModDr(void);  // Q$GModDr ($1A)
extern void   Q9M_SysFGPrDsc(void);  // Q$GPrDsc ($18)
extern void   Q9M_SysFJulian(void);  // Q$Julian ($20)
extern void   Q9M_SysFGregor(void);  // Q$Gregor ($54)
extern void   Q9M_SysFAProc(void);   // Q$AProc ($2C)
extern void   Q9M_SysFGPrDBT(void);  // Q$GPrDBT ($1F)
extern void   Q9M_SysFAllPrc(void);  // Q$AllPrc ($4B)
extern void   Q9M_SysFDelPrc(void);  // Q$DelPrc ($4C)
extern void   Q9M_SysFSysID(void);   // Q$SysID ($55)
extern void   Q9M_SysFFindPD(void);  // Q$FindPD ($2F)
extern void   Q9M_SysFSigMask(void); // Q$SigMask ($57)
extern void   Q9M_SysFIcpt(void);    // Q$Icpt ($09)
extern void   Q9M_SysFTrans(void);   // Q$Trans ($60)
extern void   Q9M_SysFDatMod(void);  // Q$DatMod ($25)
extern void   Q9M_SysFAlarm(void);   // Q$Alarm ($56)
extern void   Q9M_SysFPanic(void);   // Q$Panic ($5E)
extern void   Q9M_SysFRetPD(void);   // Q$RetPD ($31)
extern void   Q9M_SysFMove(void);    // Q$Move ($38)
extern void   Q9M_SysFVModul(void);  // Q$VModul ($2E)
extern void   Q9M_SysFSRqCMem(void); // Q$SRqCMem ($5C)
extern void   Q9M_SysFTLink(void);   // Q$TLink ($21)
extern void   Q9M_SysFCCtl(void);    // Q$CCtl ($5A)
#ifdef Q9M_DEBUG
extern void   Q9M_SysFQ9Dbg(void);        // Q$Q9Dbg ($7F)
extern void   Q9M_DbgLogEntryImpl(void);  // q9m68k_dbg.c: trap entry hook
extern void   Q9M_DbgLogReturnImpl(void); // q9m68k_dbg.c: trap return hook
extern int    Q9M_SysFQ9DbgImpl(void);    // q9m68k_dbg.c: Q$Q9Dbg
extern void   Q9M_DbgInit(void);          // q9m68k_dbg.c: trace buffer and filter
#endif
extern void   Q9M_SysFSetSys(void);       // Q$SetSys ($27)
extern void   Q9M_SysFTime(void);         // Q$Time ($15)
extern void   Q9M_SysFSTime(void);        // Q$STime ($16)
extern void   Q9M_SysFSchBit(void);       // Q$SchBit ($12)
extern void   Q9M_SysFAllBit(void);       // Q$AllBit ($13)
extern void   Q9M_SysFDelBit(void);       // Q$DelBit ($14)
extern void   Q9M_SysFGBlkMp(void);       // Q$GBlkMp ($19)
extern void   Q9M_SysFSema(void);         // Q$Sema ($62)
extern void   Q9M_SysFChain(void);        // Q$Chain ($05)
extern void   Q9M_SysFRTE(void);          // Q$RTE ($1E)
extern void   Q9M_SysFSigReset(void);     // Q$SigReset ($63)
extern void   Q9M_SysFSTrap(void);        // Q$STrap ($0E)
extern void   Q9M_SysFEvent(void);        // Q$Event ($53)
extern void   Q9M_SysEventImpl(void);     // q9m68k_event.c
extern void   Q9M_SysEventWaitImpl(void); // q9m68k_event.c: second part of wait
extern void   Q9M_SysNProcImpl(void);     // q9m68k_nproc.c
extern void   Q9M_SysFMemImpl(void);      // q9m68k_mem.c
// C parts of the files linked last, reached through pointer cells: a "bsr" that far would
// exceed the 16-bit range (see Q9M_StrapImplPtr in q9m68k_entry.a).
extern void   Q9M_SysSTrapImpl(void);
extern void   Q9M_SysRTEImpl(void);
extern void   Q9M_SysSigResetImpl(void);
extern void   Q9M_SysChainImpl(void);
extern void   Q9M_SysChainReleaseImpl(void);
extern void   Q9M_SysSemaImpl(void);
extern void   Q9M_SysSemaWaitImpl(void);
extern void   Q9M_SysTLinkImpl(void);
extern void   Q9M_SysSetSysImpl(void);
extern void   Q9M_SysJulianImpl(void);
extern void   Q9M_SysGregorImpl(void);
extern void   Q9M_SysAlarmImpl(void);
extern void   Q9M_SysSTimeImpl(void);
extern void   Q9M_SysSchBitImpl(void);
extern void   Q9M_SysAllBitImpl(void);
extern void   Q9M_SysDelBitImpl(void);
extern void   Q9M_SysGBlkMpImpl(void);
extern Q9_u32 Q9M_SysFLinkSearchImpl(void);
extern void   Q9M_SysRetPDImpl(void);
extern void   Q9M_SysTimeImpl(void);
extern void   Q9M_SysSSvcImpl(void);
extern void   Q9M_SysFNProc(void);        // Q$NProc ($2D)
extern void   Q9M_SysUnimplemented(void); // error stub for every slot without a service
extern void   Q9M_MemTraceInit(void);     // q9m68k_debug.c
extern void   Q9M_ProcMemTrackInit(void); // q9m68k_sysmem.c
// Boot diagnosis marks (see Q9M_Entry in q9m68k_entry.a).
extern void Q9M_Diag4(void);
extern void Q9M_Diag5(void);
extern void Q9M_Diag6(void);

// Kernel cells after the compatible system global area (which ends at $1000):
//   Q9M_BootList  $1000, 64 x 8 = 512 bytes (q9m68k_entry.a)
//   Q9M_CpuCount  $1200, 4 bytes: result of Q9M_GetCpuCount, not used yet (no SMP scheduler)
#define Q9M_BOOTLIST_ADDR   0x1000UL
#define Q9M_CPUCOUNT_ADDR   0x1200UL
#define Q9M_BOOT_STATUS_ADDR 0x1224UL // 0 = ready, else the failed init stage

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_BootFail
// Description:  Latches a failed boot stage (readable even without a console).
// Parameter:    Q9_u32 stage                     stage number, 0 = no failure
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_BootFail(Q9_u32 stage)
{
    *(volatile Q9_u32 *)Q9M_BOOT_STATUS_ADDR = stage;
}

// Queue heads of the scheduler; must equal the values in q9m68k_sched.c (which explains why
// the queue fields of the system globals are not used).
#define Q9M_READYQ_SENTINEL_ADDR 0x1240UL
#define Q9M_WAITQ_SENTINEL_ADDR 0x12A0UL
#define Q9M_SLEEPQ_SENTINEL_ADDR 0x12F0UL

// Lower bound of the arena. Memory order: globals, boot chain, arena; the real start is moved
// behind the end of the highest boot module region below (large resident modules reach far).
#define Q9M_FREEMEM_BASE    0x18000UL

// The boot/system stack is at the end of RAM; the arena leaves its last Q9M_BOOTSTACK_SIZE bytes
// free. Must match Q9M_StackSize in q9m68k_entry.a.
#define Q9M_BOOTSTACK_SIZE  0x8000UL

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_PutU32 / Q9M_GetU32 / Q9M_PutU8 / Q9M_PutU16
// Description:  Access to absolute addresses (= system global offsets). Narrow fields are
//               written with their own width, never with a long (neighbours would be hit).
// Parameter:    Q9_u32 addr                      address
//               value                            value (put only)
// Return:       value (get only)
//-------------------------------------------------------------------------------------------------
static void Q9M_PutU32(Q9_u32 addr, Q9_u32 value)
{
    *(volatile Q9_u32 *)addr = value;
}

static Q9_u32 Q9M_GetU32(Q9_u32 addr)
{
    return *(volatile Q9_u32 *)addr;
}

static void Q9M_PutU8(Q9_u32 addr, Q9_u8 value)
{
    *(volatile Q9_u8 *)addr = value;
}

static void Q9M_PutU16(Q9_u32 addr, unsigned short value)
{
    *(volatile unsigned short *)addr = value;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_InitEmptyQueue
// Description:  Sets up an empty circular queue: head and tail point to the queue itself.
// Parameter:    Q9_u32 queueBase                 queue
//               Q9_u32 headOff, tailOff          offsets of head and tail
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_InitEmptyQueue(Q9_u32 queueBase, Q9_u32 headOff, Q9_u32 tailOff)
{
    Q9M_PutU32(queueBase + headOff, queueBase);
    Q9M_PutU32(queueBase + tailOff, queueBase);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_CInit
// Description:  Kernel start in C (see the file header). Boot status stages: 1 bad exception
//               group table, 2 no init module, 3 init module too short, 4 arena too small for
//               the tables, 5 MMU mode not available.
// Parameter:    none
// Return:       only on failure (the caller halts)
//-------------------------------------------------------------------------------------------------
void Q9M_CInit(void)
{
    Q9M_BootFail(0);
    Q9M_MemTraceInit();
    Q9M_ProcMemTrackInit();
    Q9M_Diag4();
    Q9M_PutU32(0x1F74UL, 0UL); // manager open routine (optional)
    Q9M_PutU32(0x1F78UL, 0UL); // manager read routine (optional)
    Q9M_PutU32(0x1F7CUL, 0UL); // manager close routine (optional)
    {   // clear the manager routine tables $1F94..$1FDF and $211C..$2167 ($80..$92)
        Q9_u32 mgrOff;
        for (mgrOff = 0UL; mgrOff < 19UL * 4UL; mgrOff += 4UL) {
            Q9M_PutU32(0x1F94UL + mgrOff, 0UL);
            Q9M_PutU32(0x211CUL + mgrOff, 0UL);
        }
    }
    Q9M_PutU32(0x1F14UL, 0UL); // no console input signal requested
    Q9M_PutU32(0x1F1CUL, 0UL); // console owned by the kernel until Q9M_SysStartProc switches
    Q9M_PutU32(0x1F84UL, (Q9_u32)(unsigned long)Q9M_FIRQHandlers);
    Q9M_PutU32(0x1F88UL, (Q9_u32)(unsigned long)Q9M_FIRQStatics);

    // Empty rings; head/tail offsets differ per kind:
    //   process queues +$30/+$34, arena control block +$8/+$C, alarm queues +$C/+$10.
    // The system-global process queues are set up for completeness only; the kernel uses its
    // own queue heads.
    Q9M_InitEmptyQueue(Q9_D_ACTIVQ, 0x30, 0x34);
    Q9M_InitEmptyQueue(Q9M_READYQ_SENTINEL_ADDR, 0x30, 0x34);
    Q9M_InitEmptyQueue(Q9_D_SLEEPQ, 0x30, 0x34);
    Q9M_InitEmptyQueue(Q9_D_WAITQ,  0x30, 0x34);
    Q9M_InitEmptyQueue(Q9M_WAITQ_SENTINEL_ADDR, 0x30, 0x34);
    Q9M_InitEmptyQueue(Q9M_SLEEPQ_SENTINEL_ADDR, 0x30, 0x34);
    Q9M_InitEmptyQueue(Q9_D_ARENA,  0x08, 0x0C);
    Q9M_InitEmptyQueue(Q9_D_ALMQ1,  0x0C, 0x10);
    Q9M_InitEmptyQueue(Q9_D_ALMQ2,  0x0C, 0x10);

    // Arena: total RAM (saved from D0 by the assembler entry) minus boot modules and boot
    // stack. An implausibly small RAM size leaves the arena empty instead of computing a
    // wrapped-around size.
    {
        Q9_u32 totalRam = *(volatile Q9_u32 *)Q9_D_TOTRAM;
        Q9_u32 freeBase = Q9M_FREEMEM_BASE;
        Q9_u32 i;

        // Start after the highest RAM region of the boot modules reported by the ROM.
        for (i = 0; i < 64UL; i++) {
            Q9_u32 base = Q9M_GetU32(Q9M_BOOTLIST_ADDR + i * 8UL);
            Q9_u32 size = Q9M_GetU32(Q9M_BOOTLIST_ADDR + i * 8UL + 4UL);
            Q9_u32 end;

            if (base == 0)
                break;
            if (totalRam != 0 && base >= totalRam)
                continue;
            end = base + size;
            if (end > freeBase)
                freeBase = end;
        }

        freeBase = (freeBase + 15UL) & ~15UL;   // 16-byte aligned blocks
        if (totalRam > freeBase + Q9M_BOOTSTACK_SIZE) {
            Q9M_ArenaInitSkipRing(freeBase, totalRam - Q9M_BOOTSTACK_SIZE);
#ifdef Q9M_DEBUG
            // The trace buffer needs the arena; a failure does not stop the boot.
            Q9M_DbgInit();
#endif
        }
    }

    // Exception vector table (q9m68k_exctable.c), in the block the boot ROM provides.
    if (Q9M_BuildExcTable() != 0) {
        Q9M_BootFail(1);
        return;
    }

    // A hardware MMU image must never continue without an initialized address space.
    if (Q9M_MmuInit() != 0) {
        Q9M_BootFail(5);
        return;
    }

    // Find the init module by name.
    {
        Q9_u32 initAvailableLen = 0;
        const Q9_u8 *initMod = Q9M_FindModuleByName((const Q9_u8 *)Q9M_BOOTLIST_ADDR, "init", &initAvailableLen);

        Q9M_Diag5();

        if (initMod != 0) {
            Q9M_PutU32(Q9_D_INIT, (Q9_u32)(unsigned long)initMod);

            // Configuration fields of the init module ($68 compat, $69 compat 2, $7A system
            // configuration). They lie beyond the $30-byte header that Q9M_ValidModuleHeader
            // checked, so the length is checked first.
            if (initAvailableLen >= 0x7C) {
                Q9M_PutU8(Q9_D_COMPAT,  initMod[0x68]);
                Q9M_PutU8(Q9_D_COMPAT2, initMod[0x69]);
                Q9M_PutU16(Q9_D_SYSCONF, (unsigned short)((initMod[0x7A] << 8) | initMod[0x7B]));

                // CPU count: optional extension of the init module, default 1 (not used yet).
                Q9M_PutU32(Q9M_CPUCOUNT_ADDR, Q9M_GetCpuCount(initMod, initAvailableLen));

                // Dispatch tables, module directory, process and path pools (q9m68k_tables.c).
                // The descriptor size (D_ProcSz) comes from the system stack size of the init
                // module; a value below the minimum is ignored with the warning of the
                // reference kernel.
                {
                    Q9_u32 tablesRc = Q9M_SetupTables(initMod, initAvailableLen);

                    if (tablesRc == 1) {
                        Q9M_BootFail(4);
                        return;
                    }
                    if (tablesRc == 2)
                        Q9M_DiagSysStkWarn();
                }

                // Enter every valid boot module into the module directory, then the services
                // into both dispatch tables. Resident system modules call kernel services not
                // only through TRAP #0 but also by jumping through the system table directly,
                // so it needs the same entries as the user table.
                Q9M_ModDirPopulateFromBootList((const Q9_u8 *)Q9M_BOOTLIST_ADDR);
                {
                    Q9_u32 usrdisBase = *(volatile Q9_u32 *)Q9_D_USRDIS;
                    Q9_u32 sysdisBase = *(volatile Q9_u32 *)Q9_D_SYSDIS;

                    Q9M_PutU32(usrdisBase + 0x00UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFLink);
                    Q9M_PutU32(usrdisBase + 0x02UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFUnLink);
                    Q9M_PutU32(usrdisBase + 0x03UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFFork);
                    Q9M_PutU32(usrdisBase + 0x22UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysDFork);
                    Q9M_PutU32(usrdisBase + 0x24UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysDExit);
                    Q9M_PutU32(usrdisBase + 0x23UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysDExec);
                    Q9M_PutU32(usrdisBase + 0x04UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFWait);
                    Q9M_PutU32(usrdisBase + 0x06UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFExit);
                    Q9M_PutU32(usrdisBase + 0x0aUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSleep);
                    Q9M_PutU32(usrdisBase + 0x0cUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFID);
                    Q9M_PutU32(usrdisBase + 0x0dUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSPrior);
                    Q9M_PutU32(usrdisBase + 0x28UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSRqMem);
                    Q9M_PutU32(usrdisBase + 0x29UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSRtMem);
                    Q9M_PutU32(usrdisBase + 0x32UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSSvc);
                    Q9M_PutU32(usrdisBase + 0x37UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGProcP);
                    Q9M_PutU32(usrdisBase + 0x84UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIOpen);
                    Q9M_PutU32(usrdisBase + 0x82UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIDup);
                    Q9M_PutU32(usrdisBase + 0x8cUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIWritLn);
                    Q9M_PutU32(usrdisBase + 0x8aUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIWrite);
                    Q9M_PutU32(usrdisBase + 0x89UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIRead);
                    Q9M_PutU32(usrdisBase + 0x8bUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIReadLn);
                    Q9M_PutU32(usrdisBase + 0x8dUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIGetStt);
                    Q9M_PutU32(usrdisBase + 0x92UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFISGetSt);
                    Q9M_PutU32(usrdisBase + 0x8eUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFISetStt);
                    Q9M_PutU32(usrdisBase + 0x88UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFISeek);
                    Q9M_PutU32(usrdisBase + 0x8fUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIClose);
                    Q9M_PutU32(usrdisBase + 0x86UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIChgDir);
                    Q9M_PutU32(usrdisBase + 0x30UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFAllPD);
                    Q9M_PutU32(usrdisBase + 0x31UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFRetPD);
                    Q9M_PutU32(usrdisBase + 0x38UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFMove);
                    Q9M_PutU32(usrdisBase + 0x21UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFTLink);
                    Q9M_PutU32(usrdisBase + 0x5aUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFCCtl);
#ifdef Q9M_DEBUG
                    // Q$Q9Dbg exists in the development kernel only ($7F stays unknown otherwise),
                    // plus the pointer cells of the trace hooks (q9m68k_entry.a).
                    Q9M_PutU32(usrdisBase + 0x7fUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFQ9Dbg);
                    Q9M_PutU32(0x210CUL, (Q9_u32)(unsigned long)Q9M_DbgLogEntryImpl);
                    Q9M_PutU32(0x2110UL, (Q9_u32)(unsigned long)Q9M_DbgLogReturnImpl);
                    Q9M_PutU32(0x2114UL, (Q9_u32)(unsigned long)Q9M_SysFQ9DbgImpl);
#endif
                    Q9M_PutU32(usrdisBase + 0x27UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSetSys);
                    Q9M_PutU32(usrdisBase + 0x2eUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFVModul);
                    Q9M_PutU32(usrdisBase + 0x5cUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSRqCMem);
                    Q9M_PutU32(usrdisBase + 0x2aUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIRQ);
                    Q9M_PutU32(usrdisBase + 0x61UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFFIRQ);
                    Q9M_PutU32(usrdisBase + 0x10UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFPrsNam);
                    Q9M_PutU32(usrdisBase + 0x11UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFCmpNam);
                    Q9M_PutU32(usrdisBase + 0x1bUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFCpyMem);
                    Q9M_PutU32(usrdisBase + 0x1cUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSUser);
                    Q9M_PutU32(usrdisBase + 0x17UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFCRC);
                    Q9M_PutU32(usrdisBase + 0x1dUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFUnLoad);
                    Q9M_PutU32(usrdisBase + 0x18UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGPrDsc);
                    Q9M_PutU32(usrdisBase + 0x1aUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGModDr);
                    Q9M_PutU32(usrdisBase + 0x26UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSetCRC);
                    Q9M_PutU32(usrdisBase + 0x20UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFJulian);
                    Q9M_PutU32(usrdisBase + 0x54UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGregor);
                    Q9M_PutU32(usrdisBase + 0x1fUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGPrDBT);
                    Q9M_PutU32(usrdisBase + 0x2cUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFAProc);
                    Q9M_PutU32(usrdisBase + 0x4bUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFAllPrc);
                    Q9M_PutU32(usrdisBase + 0x4cUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFDelPrc);
                    Q9M_PutU32(usrdisBase + 0x55UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSysID);
                    Q9M_PutU32(usrdisBase + 0x2fUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFFindPD);
                    Q9M_PutU32(usrdisBase + 0x57UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSigMask);
                    Q9M_PutU32(usrdisBase + 0x09UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIcpt);
                    Q9M_PutU32(usrdisBase + 0x60UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFTrans);
                    Q9M_PutU32(usrdisBase + 0x25UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFDatMod);
                    Q9M_PutU32(usrdisBase + 0x56UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFAlarm);
                    Q9M_PutU32(usrdisBase + 0x15UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFTime);
                    Q9M_PutU32(usrdisBase + 0x16UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSTime);
                    Q9M_PutU32(usrdisBase + 0x12UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSchBit);
                    Q9M_PutU32(usrdisBase + 0x13UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFAllBit);
                    Q9M_PutU32(usrdisBase + 0x14UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFDelBit);
                    Q9M_PutU32(usrdisBase + 0x19UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGBlkMp);
                    Q9M_PutU32(usrdisBase + 0x62UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSema);
                    Q9M_PutU32(usrdisBase + 0x05UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFChain);
                    Q9M_PutU32(usrdisBase + 0x1eUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFRTE);
                    Q9M_PutU32(usrdisBase + 0x63UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSigReset);
                    Q9M_PutU32(usrdisBase + 0x0eUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSTrap);
                    Q9M_PutU32(usrdisBase + 0x53UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFEvent);
                    // Pointer cells of the C parts that the assembler handlers reach neither by
                    // bsr (too far) nor by absolute jsr (see Q9M_EventImplPtr, q9m68k_entry.a).
                    Q9M_PutU32(0x1E40UL, (Q9_u32)(unsigned long)Q9M_SysEventImpl);
                    Q9M_PutU32(0x1E4CUL, (Q9_u32)(unsigned long)Q9M_SysEventWaitImpl);
                    Q9M_PutU32(0x1E54UL, (Q9_u32)(unsigned long)Q9M_SysNProcImpl);
                    Q9M_PutU32(0x1E58UL, (Q9_u32)(unsigned long)Q9M_SysSTrapImpl);
                    Q9M_PutU32(0x1E5CUL, (Q9_u32)(unsigned long)Q9M_SysRTEImpl);
                    Q9M_PutU32(0x1E60UL, (Q9_u32)(unsigned long)Q9M_SysSigResetImpl);
                    Q9M_PutU32(0x1E64UL, (Q9_u32)(unsigned long)Q9M_SysChainImpl);
                    Q9M_PutU32(0x1E68UL, (Q9_u32)(unsigned long)Q9M_SysChainReleaseImpl);
                    Q9M_PutU32(0x1E6CUL, (Q9_u32)(unsigned long)Q9M_SysSemaImpl);
                    Q9M_PutU32(0x1E70UL, (Q9_u32)(unsigned long)Q9M_SysSemaWaitImpl);
                    Q9M_PutU32(0x1E88UL, (Q9_u32)(unsigned long)Q9M_SysTLinkImpl);
                    Q9M_PutU32(0x1E8CUL, (Q9_u32)(unsigned long)Q9M_SysSetSysImpl);
                    Q9M_PutU32(0x1E90UL, (Q9_u32)(unsigned long)Q9M_SysJulianImpl);
                    Q9M_PutU32(0x1E94UL, (Q9_u32)(unsigned long)Q9M_SysGregorImpl);
                    Q9M_PutU32(0x1E98UL, (Q9_u32)(unsigned long)Q9M_SysAlarmImpl);
                    Q9M_PutU32(0x1EA0UL, (Q9_u32)(unsigned long)Q9M_SysSTimeImpl);
                    Q9M_PutU32(0x1EA4UL, (Q9_u32)(unsigned long)Q9M_SysSchBitImpl);
                    Q9M_PutU32(0x1EA8UL, (Q9_u32)(unsigned long)Q9M_SysAllBitImpl);
                    Q9M_PutU32(0x1EACUL, (Q9_u32)(unsigned long)Q9M_SysDelBitImpl);
                    Q9M_PutU32(0x1EB0UL, (Q9_u32)(unsigned long)Q9M_SysGBlkMpImpl);
                    Q9M_PutU32(0x1E9CUL, (Q9_u32)(unsigned long)Q9M_SysTimeImpl);
                    Q9M_PutU32(0x1EB4UL, (Q9_u32)(unsigned long)Q9M_SysSSvcImpl);
                    Q9M_PutU32(0x1EB8UL, (Q9_u32)(unsigned long)Q9M_SysFMemImpl);
                    Q9M_PutU32(0x1EE8UL, (Q9_u32)(unsigned long)Q9M_SysDForkImpl);
                    Q9M_PutU32(0x1EF8UL, (Q9_u32)(unsigned long)Q9M_SysDExitImpl);
                    Q9M_PutU32(0x1EFCUL, (Q9_u32)(unsigned long)Q9M_SysDExecImpl);
                    Q9M_PutU32(0x1F70UL, (Q9_u32)(unsigned long)Q9M_SysFLinkSearchImpl);
                    Q9M_PutU32(0x1F80UL, (Q9_u32)(unsigned long)Q9M_SysRetPDImpl);
                    Q9M_PutU32(usrdisBase + 0x5eUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFPanic);
                    Q9M_PutU32(usrdisBase + 0x2dUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFNProc);
                    Q9M_PutU32(usrdisBase + 0x58UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFChkMem);
                    Q9M_PutU32(usrdisBase + 0x52UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSysDbgUser);
                    Q9M_PutU32(usrdisBase + 0x66UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFPwrMan);
                    Q9M_PutU32(usrdisBase + 0x4eUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFFModul);
                    Q9M_PutU32(usrdisBase + 0x07UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFMem);
                    Q9M_PutU32(usrdisBase + 0x3aUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFPermit);
                    Q9M_PutU32(usrdisBase + 0x3bUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFProtect);
                    Q9M_PutU32(usrdisBase + 0x40UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFDelTsk);
                    Q9M_PutU32(usrdisBase + 0x5bUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGSPUMp);
                    Q9M_PutU32(usrdisBase + 0x08UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSend);

                    Q9M_PutU32(sysdisBase + 0x00UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFLink);
                    Q9M_PutU32(sysdisBase + 0x02UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFUnLink);
                    Q9M_PutU32(sysdisBase + 0x03UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFFork);
                    Q9M_PutU32(sysdisBase + 0x22UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysDFork);
                    Q9M_PutU32(sysdisBase + 0x24UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysDExit);
                    Q9M_PutU32(sysdisBase + 0x23UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysDExec);
                    Q9M_PutU32(sysdisBase + 0x04UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFWait);
                    Q9M_PutU32(sysdisBase + 0x06UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFExit);
                    Q9M_PutU32(sysdisBase + 0x0aUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSleep);
                    Q9M_PutU32(sysdisBase + 0x0cUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFID);
                    Q9M_PutU32(sysdisBase + 0x0dUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSPrior);
                    Q9M_PutU32(sysdisBase + 0x28UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSRqMem);
                    Q9M_PutU32(sysdisBase + 0x29UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSRtMem);
                    Q9M_PutU32(sysdisBase + 0x32UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSSvc);
                    Q9M_PutU32(sysdisBase + 0x37UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGProcP);
                    Q9M_PutU32(sysdisBase + 0x84UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIOpen);
                    Q9M_PutU32(sysdisBase + 0x82UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIDup);
                    Q9M_PutU32(sysdisBase + 0x8cUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIWritLn);
                    Q9M_PutU32(sysdisBase + 0x8aUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIWrite);
                    Q9M_PutU32(sysdisBase + 0x89UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIRead);
                    Q9M_PutU32(sysdisBase + 0x8bUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIReadLn);
                    Q9M_PutU32(sysdisBase + 0x8dUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIGetStt);
                    Q9M_PutU32(sysdisBase + 0x92UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFISGetSt);
                    Q9M_PutU32(sysdisBase + 0x8eUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFISetStt);
                    Q9M_PutU32(sysdisBase + 0x88UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFISeek);
                    Q9M_PutU32(sysdisBase + 0x8fUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIClose);
                    Q9M_PutU32(sysdisBase + 0x86UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIChgDir);
                    Q9M_PutU32(sysdisBase + 0x30UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFAllPD);
                    Q9M_PutU32(sysdisBase + 0x31UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFRetPD);
                    Q9M_PutU32(sysdisBase + 0x38UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFMove);
                    Q9M_PutU32(sysdisBase + 0x21UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFTLink);
                    Q9M_PutU32(sysdisBase + 0x5aUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFCCtl);
#ifdef Q9M_DEBUG
                    Q9M_PutU32(sysdisBase + 0x7fUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFQ9Dbg);
#endif
                    Q9M_PutU32(sysdisBase + 0x27UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSetSys);
                    Q9M_PutU32(sysdisBase + 0x2eUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFVModul);
                    Q9M_PutU32(sysdisBase + 0x5cUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSRqCMem);
                    Q9M_PutU32(sysdisBase + 0x2aUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIRQ);
                    Q9M_PutU32(sysdisBase + 0x61UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFFIRQ);
                    Q9M_PutU32(sysdisBase + 0x10UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFPrsNam);
                    Q9M_PutU32(sysdisBase + 0x11UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFCmpNam);
                    Q9M_PutU32(sysdisBase + 0x1bUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFCpyMem);
                    Q9M_PutU32(sysdisBase + 0x1cUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSUser);
                    Q9M_PutU32(sysdisBase + 0x17UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFCRC);
                    Q9M_PutU32(sysdisBase + 0x1dUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFUnLoad);
                    Q9M_PutU32(sysdisBase + 0x18UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGPrDsc);
                    Q9M_PutU32(sysdisBase + 0x1aUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGModDr);
                    Q9M_PutU32(sysdisBase + 0x26UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSetCRC);
                    Q9M_PutU32(sysdisBase + 0x20UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFJulian);
                    Q9M_PutU32(sysdisBase + 0x54UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGregor);
                    Q9M_PutU32(sysdisBase + 0x1fUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGPrDBT);
                    Q9M_PutU32(sysdisBase + 0x2cUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFAProc);
                    Q9M_PutU32(sysdisBase + 0x4bUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFAllPrc);
                    Q9M_PutU32(sysdisBase + 0x4cUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFDelPrc);
                    Q9M_PutU32(sysdisBase + 0x55UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSysID);
                    Q9M_PutU32(sysdisBase + 0x2fUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFFindPD);
                    Q9M_PutU32(sysdisBase + 0x57UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSigMask);
                    Q9M_PutU32(sysdisBase + 0x09UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFIcpt);
                    Q9M_PutU32(sysdisBase + 0x60UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFTrans);
                    Q9M_PutU32(sysdisBase + 0x25UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFDatMod);
                    Q9M_PutU32(sysdisBase + 0x56UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFAlarm);
                    Q9M_PutU32(sysdisBase + 0x15UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFTime);
                    Q9M_PutU32(sysdisBase + 0x16UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSTime);
                    Q9M_PutU32(sysdisBase + 0x12UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSchBit);
                    Q9M_PutU32(sysdisBase + 0x13UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFAllBit);
                    Q9M_PutU32(sysdisBase + 0x14UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFDelBit);
                    Q9M_PutU32(sysdisBase + 0x19UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGBlkMp);
                    Q9M_PutU32(sysdisBase + 0x62UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSema);
                    Q9M_PutU32(sysdisBase + 0x05UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFChain);
                    Q9M_PutU32(sysdisBase + 0x1eUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFRTE);
                    Q9M_PutU32(sysdisBase + 0x63UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSigReset);
                    Q9M_PutU32(sysdisBase + 0x0eUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSTrap);
                    Q9M_PutU32(sysdisBase + 0x53UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFEvent);
                    Q9M_PutU32(sysdisBase + 0x5eUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFPanic);
                    Q9M_PutU32(sysdisBase + 0x2dUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFNProc);
                    Q9M_PutU32(sysdisBase + 0x58UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFChkMem);
                    Q9M_PutU32(sysdisBase + 0x52UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSysDbg);
                    Q9M_PutU32(sysdisBase + 0x66UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFPwrMan);
                    Q9M_PutU32(sysdisBase + 0x4eUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFFModul);
                    Q9M_PutU32(sysdisBase + 0x07UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFMem);
                    Q9M_PutU32(sysdisBase + 0x3aUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFPermit);
                    Q9M_PutU32(sysdisBase + 0x3bUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFProtect);
                    Q9M_PutU32(sysdisBase + 0x3fUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFAllTsk);
                    Q9M_PutU32(sysdisBase + 0x40UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFDelTsk);
                    Q9M_PutU32(sysdisBase + 0x5bUL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFGSPUMp);
                    Q9M_PutU32(sysdisBase + 0x08UL * 4UL, (Q9_u32)(unsigned long)Q9M_SysFSend);

                    // Every slot still 0 gets the error stub: a module that jumps through the
                    // table to an empty slot would otherwise jump to address 0, into the system
                    // global data.
                    {
                        Q9_u32 slot;
                        for (slot = 0; slot < 256UL; slot++) {
                            if (Q9M_GetU32(usrdisBase + slot * 4UL) == 0)
                                Q9M_PutU32(usrdisBase + slot * 4UL, (Q9_u32)(unsigned long)Q9M_SysUnimplemented);
                            if (Q9M_GetU32(sysdisBase + slot * 4UL) == 0)
                                Q9M_PutU32(sysdisBase + slot * 4UL, (Q9_u32)(unsigned long)Q9M_SysUnimplemented);
                        }
                    }
                }
            }
            else {
                Q9M_BootFail(3);
                return;
            }
        } else {
            Q9M_BootFail(2);
            return;
        }
    }

    // The link bridge is used by the first process; set its pointer cells again after all table
    // setup (the early registration also initializes scratch regions of boot services).
    Q9M_PutU32(0x1F70UL, (Q9_u32)(unsigned long)Q9M_SysFLinkSearchImpl);
    Q9M_PutU32(0x1F80UL, (Q9_u32)(unsigned long)Q9M_SysRetPDImpl);

    // First processes and scheduler start. Order: create the processes (they go to the active
    // queue), create the idle descriptor (before any process could switch to it), pick the first
    // process, start the timer, enter the first process. Any failure falls through to the halt
    // loop.
    {
        Q9_u32 picked;

#if defined(Q9M_DEBUG) && !defined(Q9M_BOOT_SYSGO)
        // Development kernel, default boot: test process A (it also starts the I/O manager).
#if Q9M_BOOT_STARTUP
        Q9M_ProcCreate((Q9_u32)(unsigned long)Q9M_TestProcA, 5);
#else
        Q9M_ProcCreate((Q9_u32)(unsigned long)Q9M_TestProcA, 5);
        Q9M_ProcCreate((Q9_u32)(unsigned long)Q9M_TestProcB, 3);
#endif
#else
        // Atomic kernel (and development with Q9M_BOOT_SYSGO): real start process.
        Q9M_ProcCreate((Q9_u32)(unsigned long)Q9M_SysStartProc, 5);
#endif

        // The idle descriptor stores its own address in Q9M_IdleProcDesc; if it fails, the cell
        // stays 0 and the assembler side falls back to the panic path.
        Q9M_ProcCreateIdle((Q9_u32)(unsigned long)Q9M_IdleProcLoop);

        picked = Q9M_SchedFirstPick();

        if (picked != 0) {
            Q9M_Diag6();
            Q9M_TimerActivate();
            Q9M_SchedRun();     // does not return
        }
    }

    return;
}
