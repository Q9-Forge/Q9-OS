//-------------------------------------------------------------------------------------------------
// File:         q9m68k_exctable.c
//
// Description:  Exception vector table and interrupt registration: builds the 256-entry vector
//               table at start-up, Q$IRQ (callcode $2A, polling table) and Q$FIRQ (callcode
//               $61, fast interrupt handler per vector).
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Vector table: system global $68 points to a 1024-byte block from the boot ROM (256 vectors x
// 4 bytes). A short table of group sizes (the 68030 vector groups) is expanded into it at boot;
// vectors 0/1 (reset SP/PC) are not touched, so the groups must add up to 254. Every vector
// first gets the halt handler Q9M_ExcTrap; then TRAP #0, trace, TRAP #1-15, the timer and the
// autovectors get their real handlers, and VBR is set to the table.
//
// A system module must not contain initialized pointer data (the linker refuses relocated
// addresses as data in a system module). The group table therefore holds only counts, and all
// handler addresses are written by code at run time.
//
// The slot step is sizeof(Q9M_ExcHandler), not 4: a function pointer is 8 bytes on a 64-bit
// test host.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef void (*Q9M_ExcHandler)(void);

#ifndef Q9_D_EXCJMP
#define Q9_D_EXCJMP 0x068UL   // see q9m68k_sysglob.h; a host test may override it
#endif

#define Q9M_EXCTABLE_TOTAL    256  // 256 CPU vectors
#define Q9M_EXCTABLE_RESERVED 2    // vectors 0/1 (reset SP/PC), not in the group table

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ExcDefault
// Description:  Endless loop; kept for the host test (the table uses Q9M_ExcTrap).
// Parameter:    none
// Return:       never
//-------------------------------------------------------------------------------------------------
static void Q9M_ExcDefault(void)
{
    for (;;) { }
}

// Handlers in q9m68k_entry.a. They are no normal C functions (they end with rte and have their
// own register conventions); only their addresses are needed here.
extern void Q9M_ExcTrap(void);         // halt handler: keeps vector, PC and SR
extern void Q9M_TrapDispatch(void);    // TRAP #0: system call dispatcher
extern void Q9M_TCallDispatch(void);   // TRAP #1-15: trap handler modules (Q$TLink)

// Sets VBR (movec, privileged). Without it VBR stays at 0 (boot ROM default) and the CPU
// vectors through the cleared low memory instead of this table.
extern void Q9M_SetVBR(Q9_u32 tableBase);

extern void Q9M_TimerIRQHandler(void);  // vector 30: board timer (autovector level 6, 10 ms)
extern void Q9M_IRQDispatch(void);      // polling dispatch for Q$IRQ entries
extern void Q9M_FIRQDispatch(void);     // short prologue for Q$FIRQ handlers
extern void Q9M_TraceHandler(void);     // vector 9: single step for Q$DExec

// Group sizes of the 68030 vector table (counts only, see the file header); they add up to 254.
static const Q9_u16 Q9M_ExcGroupCounts[] = {
    2,    // 2-3:    bus/address error
    5,    // 4-8:    illegal instruction, zero divide, CHK, TRAPV, privilege violation
    1,    // 9:      trace
    5,    // 10-14:  line A/F emulator, reserved, coprocessor, format error
    1,    // 15:     uninitialized interrupt
    8,    // 16-23:  reserved
    1,    // 24:     spurious interrupt
    7,    // 25-31:  autovectors level 1-7
    1,    // 32:     TRAP #0
    15,   // 33-47:  TRAP #1-15
    7,    // 48-54:  FPU exceptions
    2,    // 55-56:  FP unimplemented data type, MMU configuration error
    7,    // 57-63:  MMU errors, reserved
    192   // 64-255: user vectors
};

#define Q9M_EXCSOURCE_COUNT (sizeof(Q9M_ExcGroupCounts) / sizeof(Q9M_ExcGroupCounts[0]))

// Polling table of Q$IRQ: 12 entries of 20 bytes at $1500..$15EF. It must end before $1600,
// the first scratch cell of other services: a larger table once overlapped scratch cells, a
// stale value made a slot look valid and the dispatcher jumped into a data buffer. New
// scratch cells must be checked against the whole range of a table, not only its start.
#ifndef Q9M_IRQTAB_BASE
#define Q9M_IRQTAB_BASE   0x1500UL
#endif
#define Q9M_IRQTAB_SLOTS  12UL
#define Q9M_IRQTAB_ENTSZ  20UL
#define Q9M_IRQ_OFF_VECTOR  0UL      // 0 = slot free
#define Q9M_IRQ_OFF_PRIO    4UL
#define Q9M_IRQ_OFF_ISR     8UL
#define Q9M_IRQ_OFF_STATIC  12UL
#define Q9M_IRQ_OFF_PORT    16UL

// The table holds 32-bit fields. A 64-bit host test has a wider unsigned long, so exactly four
// bytes are read and written here.
static Q9_u32 Q9M_IRQGet(Q9_u32 addr) { return (Q9_u32)*(volatile unsigned int *)addr; }
static void   Q9M_IRQSet(Q9_u32 addr, Q9_u32 v) { *(volatile unsigned int *)addr = (unsigned int)v; }

// Q$FIRQ allows one latency-sensitive handler per vector; it gets only D0 (vector) and A2 (its
// static pointer). Q9M_IRQDispatch checks these arrays before the polling table, so both share
// the exception frame and the vector installation.
Q9_u32 Q9M_FIRQHandlers[Q9M_EXCTABLE_TOTAL];
Q9_u32 Q9M_FIRQStatics[Q9M_EXCTABLE_TOTAL];

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_IRQHasVector / Q9M_IRQHasAny
// Description:  Tell whether the polling table has an entry for a vector / any entry.
// Parameter:    Q9_u32 vector                    vector number (HasVector only)
// Return:       int                              1 if yes, else 0
//-------------------------------------------------------------------------------------------------
static int Q9M_IRQHasVector(Q9_u32 vector)
{
    Q9_u32 i;
    for (i = 0; i < Q9M_IRQTAB_SLOTS; i++) {
        Q9_u32 slot = Q9M_IRQTAB_BASE + i * Q9M_IRQTAB_ENTSZ;
        if (Q9M_IRQGet(slot + Q9M_IRQ_OFF_VECTOR) == vector)
            return 1;
    }
    return 0;
}

static int Q9M_IRQHasAny(void)
{
    Q9_u32 i;
    for (i = 0; i < Q9M_IRQTAB_SLOTS; i++) {
        Q9_u32 slot = Q9M_IRQTAB_BASE + i * Q9M_IRQTAB_ENTSZ;
        if (Q9M_IRQGet(slot + Q9M_IRQ_OFF_VECTOR) != 0)
            return 1;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcIRQ
// Description:  Q$IRQ: enters (or with isr = 0 removes) a device in the polling table. Several
//               devices may share a vector; an entry is identified by vector and static
//               storage. A device driver calls it with D0.b = vector, D1.b = priority, A0 =
//               service routine, A2 = static storage, A3 = port. The vector itself and all
//               autovectors 25..31 (except the timer, 30) are pointed to Q9M_IRQDispatch: a
//               device does not always interrupt with its own vector (a DUART answers the
//               acknowledge with an autovector), and the dispatcher then polls the whole table.
//               When the last entry of a vector goes, the vector returns to its default, so a
//               spurious interrupt reaches the normal handler again.
// Parameter:    Q9_u32 vector                    vector number
//               Q9_u32 prio                      priority
//               Q9_u32 isr                       service routine, 0 = remove
//               Q9_u32 statics                   static storage of the driver
//               Q9_u32 port                      device port
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcIRQ(Q9_u32 vector, Q9_u32 prio, Q9_u32 isr,
                Q9_u32 statics, Q9_u32 port, Q9_u16 *outError)
{
    Q9_u32 i;
    Q9_u32 slot;
    Q9_u32 freeSlot = 0;

    *outError = 0;

    if (isr == 0) {
        for (i = 0; i < Q9M_IRQTAB_SLOTS; i++) {
            slot = Q9M_IRQTAB_BASE + i * Q9M_IRQTAB_ENTSZ;
            if (Q9M_IRQGet(slot + Q9M_IRQ_OFF_VECTOR) == vector &&
                Q9M_IRQGet(slot + Q9M_IRQ_OFF_STATIC) == statics) {
                Q9M_IRQSet(slot + Q9M_IRQ_OFF_VECTOR, 0);
                Q9M_IRQSet(slot + Q9M_IRQ_OFF_ISR, 0);
                Q9M_IRQSet(slot + Q9M_IRQ_OFF_PRIO, 0);
                Q9M_IRQSet(slot + Q9M_IRQ_OFF_STATIC, 0);
                Q9M_IRQSet(slot + Q9M_IRQ_OFF_PORT, 0);

                // No stale dispatcher after the last device of a vector has gone.
                {
                    Q9_u32 j;
                    int sameVector = 0;
                    Q9_u32 tableBase = *(volatile Q9_u32 *)Q9_D_EXCJMP;
                    for (j = 0; j < Q9M_IRQTAB_SLOTS; j++) {
                        Q9_u32 other = Q9M_IRQTAB_BASE + j * Q9M_IRQTAB_ENTSZ;
                        if (Q9M_IRQGet(other + Q9M_IRQ_OFF_VECTOR) == vector) {
                            sameVector = 1;
                            break;
                        }
                    }
                    if (!sameVector && tableBase != 0 && vector < Q9M_EXCTABLE_TOTAL && vector != 30) {
                        *(Q9M_ExcHandler *)(tableBase + vector * sizeof(Q9M_ExcHandler)) =
                            (Q9M_FIRQHandlers[vector] != 0) ? Q9M_FIRQDispatch : Q9M_ExcTrap;
                    }

                    // The autovectors are shared by all polled devices: restore them only when
                    // the whole table is empty; vector 30 stays the timer.
                    if (!sameVector && vector >= 25 && vector <= 31 && vector != 30) {
                        int anyEntry = 0;
                        for (j = 0; j < Q9M_IRQTAB_SLOTS; j++) {
                            Q9_u32 other = Q9M_IRQTAB_BASE + j * Q9M_IRQTAB_ENTSZ;
                            if (Q9M_IRQGet(other + Q9M_IRQ_OFF_VECTOR) != 0) {
                                anyEntry = 1;
                                break;
                            }
                        }
                        if (!anyEntry && tableBase != 0) {
                            Q9_u32 av;
                            for (av = 25; av <= 31; av++) {
                                if (av != 30 && Q9M_FIRQHandlers[av] == 0)
                                    *(Q9M_ExcHandler *)(tableBase + av * sizeof(Q9M_ExcHandler)) = Q9M_ExcTrap;
                            }
                        }
                    }
                }
                return 1;
            }
        }
        *outError = 0x00E1U;            // bad parameter: no such entry
        return 0;
    }

    // Vector 30 (board timer) is allowed as well.
    if (vector < Q9M_EXCTABLE_RESERVED || vector >= Q9M_EXCTABLE_TOTAL) {
        *outError = 0x00E1U;            // bad parameter: reserved or invalid vector
        return 0;
    }

    for (i = 0; i < Q9M_IRQTAB_SLOTS; i++) {
        slot = Q9M_IRQTAB_BASE + i * Q9M_IRQTAB_ENTSZ;
        if (Q9M_IRQGet(slot + Q9M_IRQ_OFF_VECTOR) == 0) {
            if (freeSlot == 0)
                freeSlot = slot;
        } else if (Q9M_IRQGet(slot + Q9M_IRQ_OFF_VECTOR) == vector &&
                   Q9M_IRQGet(slot + Q9M_IRQ_OFF_STATIC) == statics) {
            freeSlot = slot;            // same driver again: update, no error
            break;
        }
    }

    if (freeSlot == 0) {
        *outError = 0x00CAU;            // polling table full
        return 0;
    }

    Q9M_IRQSet(freeSlot + Q9M_IRQ_OFF_PRIO, prio);
    Q9M_IRQSet(freeSlot + Q9M_IRQ_OFF_ISR, isr);
    Q9M_IRQSet(freeSlot + Q9M_IRQ_OFF_STATIC, statics);
    Q9M_IRQSet(freeSlot + Q9M_IRQ_OFF_PORT, port);
    Q9M_IRQSet(freeSlot + Q9M_IRQ_OFF_VECTOR, vector);   // last: makes the slot valid

    // Switch delivery on. Vector 30 keeps Q9M_TimerIRQHandler, which polls vector 30 itself.
    if (vector < Q9M_EXCTABLE_TOTAL && vector != 30) {
        Q9_u32 tableBase = *(volatile Q9_u32 *)Q9_D_EXCJMP;

        if (tableBase != 0) {
            if (Q9M_FIRQHandlers[vector] == 0) {
                Q9M_ExcHandler *slotPtr =
                    (Q9M_ExcHandler *)(tableBase + vector * sizeof(Q9M_ExcHandler));
                *slotPtr = Q9M_IRQDispatch;
            }

            {
                Q9_u32 av;

                for (av = 25; av <= 31; av++) {
                    Q9M_ExcHandler *avSlot;

                    if (av == 30 || Q9M_FIRQHandlers[av] != 0) {
                        continue;
                    }
                    avSlot = (Q9M_ExcHandler *)(tableBase + av * sizeof(Q9M_ExcHandler));
                    *avSlot = Q9M_IRQDispatch;
                }
            }
        }
    }
    return 1;
}

// Scratch cells for the assembler entry of Q$IRQ.
#ifndef Q9M_IRQ_SCRATCH_VECTOR
#define Q9M_IRQ_SCRATCH_VECTOR  0x13C8UL
#define Q9M_IRQ_SCRATCH_PRIO    0x13CCUL
#define Q9M_IRQ_SCRATCH_ISR     0x13D0UL
#define Q9M_IRQ_SCRATCH_STATIC  0x13D4UL
#define Q9M_IRQ_SCRATCH_PORT    0x13D8UL
#define Q9M_IRQ_SCRATCH_ERROR   0x13DCUL
#define Q9M_IRQ_SCRATCH_SUCCESS 0x13E0UL
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysIRQImpl
// Description:  Bridge for Q$IRQ.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysIRQImpl(void)
{
    Q9_u16 err = 0;
    int ok = Q9M_ProcIRQ(Q9M_IRQGet(Q9M_IRQ_SCRATCH_VECTOR),
                         Q9M_IRQGet(Q9M_IRQ_SCRATCH_PRIO),
                         Q9M_IRQGet(Q9M_IRQ_SCRATCH_ISR),
                         Q9M_IRQGet(Q9M_IRQ_SCRATCH_STATIC),
                         Q9M_IRQGet(Q9M_IRQ_SCRATCH_PORT), &err);
    Q9M_IRQSet(Q9M_IRQ_SCRATCH_ERROR, (Q9_u32)err);
    Q9M_IRQSet(Q9M_IRQ_SCRATCH_SUCCESS, ok ? 1UL : 0UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcFIRQ
// Description:  Q$FIRQ: D0 = vector, D1.b reserved (must be 0), A0 = fast service routine
//               (0 = remove), A2 = its static pointer. Valid vectors are the autovectors
//               25..31 (30, the timer, included) and the external vectors 64..255. A vector
//               has at most one fast handler.
// Parameter:    Q9_u32 vector                    vector number
//               Q9_u32 reservedD1                D1 of the caller
//               Q9_u32 isr                       service routine, 0 = remove
//               Q9_u32 statics                   static pointer
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcFIRQ(Q9_u32 vector, Q9_u32 reservedD1, Q9_u32 isr,
                 Q9_u32 statics, Q9_u16 *outError)
{
    Q9_u32 tableBase;

    *outError = 0;
    if ((reservedD1 & 0xFFUL) != 0 ||
        ((vector < 25UL || vector > 31UL) && vector < 64UL) ||
        vector >= Q9M_EXCTABLE_TOTAL) {
        *outError = 0x00E1U;            // bad parameter
        return 0;
    }

    tableBase = *(volatile Q9_u32 *)Q9_D_EXCJMP;
    if (isr == 0) {
        if (Q9M_FIRQHandlers[vector] == 0 ||
            Q9M_FIRQStatics[vector] != statics) {
            *outError = 0x00E1U;
            return 0;
        }
        Q9M_FIRQHandlers[vector] = 0;
        Q9M_FIRQStatics[vector] = 0;
        if (tableBase != 0 && vector != 30UL) {
            int needsDispatch = Q9M_IRQHasVector(vector);
            if (!needsDispatch && vector >= 25UL && vector <= 31UL && Q9M_IRQHasAny()) {
                needsDispatch = 1;
            }
            *(Q9M_ExcHandler *)(tableBase + vector * sizeof(Q9M_ExcHandler)) =
                needsDispatch ? Q9M_IRQDispatch : Q9M_ExcTrap;
        }
        return 1;
    }

    if (Q9M_FIRQHandlers[vector] != 0) {
        *outError = 0x00D4U;            // the vector already has a fast handler
        return 0;
    }
    Q9M_FIRQHandlers[vector] = isr;
    Q9M_FIRQStatics[vector] = statics;
    if (tableBase != 0 && vector != 30UL) {
        *(Q9M_ExcHandler *)(tableBase + vector * sizeof(Q9M_ExcHandler)) =
            Q9M_FIRQDispatch;
    }
    return 1;
}

#ifndef Q9M_FIRQ_SCRATCH_VECTOR
#define Q9M_FIRQ_SCRATCH_VECTOR   0x1F20UL
#define Q9M_FIRQ_SCRATCH_RESERVED 0x1F24UL
#define Q9M_FIRQ_SCRATCH_ISR      0x1F28UL
#define Q9M_FIRQ_SCRATCH_STATIC   0x1F2CUL
#define Q9M_FIRQ_SCRATCH_ERROR    0x1F30UL
#define Q9M_FIRQ_SCRATCH_SUCCESS  0x1F34UL
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysFFIRQImpl
// Description:  Bridge for Q$FIRQ.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysFFIRQImpl(void)
{
    Q9_u16 err = 0;
    int ok = Q9M_ProcFIRQ(Q9M_IRQGet(Q9M_FIRQ_SCRATCH_VECTOR),
                          Q9M_IRQGet(Q9M_FIRQ_SCRATCH_RESERVED),
                          Q9M_IRQGet(Q9M_FIRQ_SCRATCH_ISR),
                          Q9M_IRQGet(Q9M_FIRQ_SCRATCH_STATIC), &err);
    Q9M_IRQSet(Q9M_FIRQ_SCRATCH_ERROR, (Q9_u32)err);
    Q9M_IRQSet(Q9M_FIRQ_SCRATCH_SUCCESS, ok ? 1UL : 0UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_BuildExcTable
// Description:  Expands the group table into the vector table, installs the real handlers and
//               sets VBR. The default is Q9M_ExcTrap (assembler), not a C function: the stack
//               check prologue of C code would fail in the context of an external module
//               (A6 = 0) and hide the real exception. The autovectors 25..31 (except the timer)
//               get Q9M_IRQDispatch from the start, because a DUART may interrupt on
//               autovector 27 before its driver runs; the dispatcher then polls the empty table
//               and returns with rte.
// Parameter:    none
// Return:       Q9_u32                           0 on success, 1 if the group table does not
//                                                add up to 254
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_BuildExcTable(void)
{
    Q9_u32 tableBase = *(volatile Q9_u32 *)Q9_D_EXCJMP;
    Q9_u32 vectorIndex = Q9M_EXCTABLE_RESERVED;
    Q9M_ExcHandler defaultHandler = (Q9M_ExcHandler)Q9M_ExcTrap;
    unsigned int i;

    for (i = 0; i < Q9M_EXCSOURCE_COUNT; i++) {
        Q9_u16 n;

        for (n = 0; n < Q9M_ExcGroupCounts[i]; n++) {
            Q9M_ExcHandler *slot;

            if (vectorIndex >= Q9M_EXCTABLE_TOTAL)
                return 1;    // more than 254 entries

            slot = (Q9M_ExcHandler *)(tableBase + vectorIndex * sizeof(Q9M_ExcHandler));
            *slot = defaultHandler;
            vectorIndex++;
        }
    }

    if (vectorIndex != Q9M_EXCTABLE_TOTAL)
        return 1;

    // Vector 32: TRAP #0, the system call dispatcher.
    {
        Q9M_ExcHandler *trapSlot = (Q9M_ExcHandler *)(tableBase + 32 * sizeof(Q9M_ExcHandler));
        *trapSlot = Q9M_TrapDispatch;
    }

    // Vector 9: trace exception, used by Q$DExec.
    {
        Q9M_ExcHandler *traceSlot =
            (Q9M_ExcHandler *)(tableBase + 9 * sizeof(Q9M_ExcHandler));
        *traceSlot = Q9M_TraceHandler;
    }

    // Vectors 33..47: TRAP #1-15, the trap handler modules.
    {
        unsigned int v;
        for (v = 33; v <= 47; v++) {
            Q9M_ExcHandler *tcallSlot = (Q9M_ExcHandler *)(tableBase + v * sizeof(Q9M_ExcHandler));
            *tcallSlot = Q9M_TCallDispatch;
        }
    }

    // Vector 30: board timer (autovector level 6). A wrong level here lets the timer interrupt
    // run into the halt handler: no crash and no output, the interrupted process just stops.
    {
        Q9M_ExcHandler *timerSlot = (Q9M_ExcHandler *)(tableBase + 30 * sizeof(Q9M_ExcHandler));
        *timerSlot = Q9M_TimerIRQHandler;
    }

    // Autovectors 25..31 except 30: polling dispatch from the start (see above).
    {
        unsigned int av;
        for (av = 25; av <= 31; av++) {
            if (av != 30) {
                Q9M_ExcHandler *avSlot = (Q9M_ExcHandler *)(tableBase + av * sizeof(Q9M_ExcHandler));
                *avSlot = Q9M_IRQDispatch;
            }
        }
    }

    Q9M_SetVBR(tableBase);

    return 0;
}
