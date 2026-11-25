//-------------------------------------------------------------------------------------------------
// File:         q9m68k_strap.c
//
// Description:  Q$STrap (callcode $0E): handlers of a process for program error exceptions
//               (bus error .. line 1111, CPU vectors 2..11).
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
// Q$STrap   in:  A0 = stack for the handler (0 = current stack), A1 = initialization table
//           out: nothing; error: carry set, D1.w = error number
//
// Table: word pairs, ended by -1. First word: byte offset of the exception in the CPU vector
// table (4 * vector number). Second word: signed distance from the pair + 4 to the handler,
// so the table can be relocated with its program module. An existing handler is replaced.
//
// The handlers go to the process descriptor: $3C = 10 handler addresses, $64 = 10 stack values,
// index = vector - 2. When the exception occurs, the kernel only replaces the PC in the
// exception frame by the handler; "rte" then enters the handler with the registers of the
// failing code. There is no way back into the failing code: a handler ends the process or
// jumps to a safe place. The own exception stack from A0 is stored but not yet used.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

#ifndef Q9M_E_BPADDR
#define Q9M_E_BPADDR 0xD2U
#endif

#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL
#endif

#ifndef Q9M_PROCDESC_EXCEPT_OFF
#define Q9M_PROCDESC_EXCEPT_OFF 0x3CUL   // 10 longs: handler addresses
#define Q9M_PROCDESC_EXSTK_OFF  0x64UL   // 10 longs: their stacks
#endif
#define Q9M_EXCEPT_SLOTS 10UL
// Distance of two table slots: 4 bytes on the target. A 64-bit test host overrides it, because
// its Q9M_SetU32 writes eight bytes.
#ifndef Q9M_EXCEPT_STRIDE
#define Q9M_EXCEPT_STRIDE 4UL
#endif

// First and last exception a process can handle (bus error .. line 1111).
#define Q9M_EXCEPT_FIRST_VECTOR 2UL
#define Q9M_EXCEPT_LAST_VECTOR  11UL

// Scratch cells for the assembler bridge (after Q$RTE/Q$SigReset at $1BD0..$1BDB).
#ifndef Q9M_STRAP_SCRATCH_STACK
#define Q9M_STRAP_SCRATCH_STACK 0x1BE4UL // Q9_u32: A0 in
#define Q9M_STRAP_SCRATCH_TABLE 0x1BE8UL // Q9_u32: A1 in
#define Q9M_STRAP_SCRATCH_ERROR 0x1BECUL // Q9_u32: D1.w out on error
#define Q9M_STRAP_SCRATCH_OK    0x1BF0UL // Q9_u32: 0/1
#define Q9M_STRAP_SCRATCH_COUNT 0x1BF4UL // Q9_u32: handlers installed
#define Q9M_STRAP_SCRATCH_VEC   0x1BF8UL // Q9_u32: vector number in (dispatch)
#define Q9M_STRAP_SCRATCH_JUMP  0x1BFCUL // Q9_u32: jump target out (0 = none)
#endif

#ifndef Q9M_CELL_ACCESSORS_PROVIDED
static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
#endif
#ifndef Q9M_STRAP_WORD_ACCESSORS
static Q9_u16 Q9M_GetU16(Q9_u32 addr) { return *(volatile Q9_u16 *)addr; }
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_StrapInstall
// Description:  Reads the initialization table and stores the handlers in the process
//               descriptor. The number of entries is limited, so a table without end mark
//               cannot make the kernel read on forever.
// Parameter:    Q9_u32 desc                      process descriptor
//               Q9_u32 tableAddr                 initialization table
//               Q9_u32 stackAddr                 handler stack (0 = current stack)
// Return:       long                             number of handlers installed, -1 for a bad
//                                                entry
//-------------------------------------------------------------------------------------------------
long Q9M_StrapInstall(Q9_u32 desc, Q9_u32 tableAddr, Q9_u32 stackAddr)
{
    Q9_u32 entry = tableAddr;
    long installed = 0;
    Q9_u32 guard;

    if (desc == 0UL || tableAddr == 0UL)
        return -1;

    for (guard = 0UL; guard < 4UL * Q9M_EXCEPT_SLOTS; guard++) {
        Q9_u16 code = Q9M_GetU16(entry);
        Q9_u16 rel;
        Q9_u32 vector, slot, handler;

        if (code == 0xFFFFU)
            break;                        // -1: end of the table

        rel = Q9M_GetU16(entry + 2UL);

        // Byte offset into the vector table, 4 bytes per vector.
        if ((code & 3U) != 0U)
            return -1;
        vector = (Q9_u32)code / 4UL;
        if (vector < Q9M_EXCEPT_FIRST_VECTOR || vector > Q9M_EXCEPT_LAST_VECTOR)
            return -1;
        slot = vector - Q9M_EXCEPT_FIRST_VECTOR;

        // Signed distance, counted from the pair + 4.
        handler = entry + 4UL + (Q9_u32)(long)(short)rel;

        Q9M_SetU32(desc + Q9M_PROCDESC_EXCEPT_OFF + slot * Q9M_EXCEPT_STRIDE, handler);
        Q9M_SetU32(desc + Q9M_PROCDESC_EXSTK_OFF + slot * Q9M_EXCEPT_STRIDE, stackAddr);
        installed++;
        entry += 4UL;
    }

    return installed;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_StrapHandlerFor
// Description:  Handler of a process for one exception.
// Parameter:    Q9_u32 desc                      process descriptor
//               Q9_u32 vector                    CPU vector number
// Return:       Q9_u32                           handler address, 0 if none (the kernel then
//                                                stops with its diagnosis as before)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_StrapHandlerFor(Q9_u32 desc, Q9_u32 vector)
{
    if (desc == 0UL)
        return 0UL;
    if (vector < Q9M_EXCEPT_FIRST_VECTOR || vector > Q9M_EXCEPT_LAST_VECTOR)
        return 0UL;
    return Q9M_GetU32(desc + Q9M_PROCDESC_EXCEPT_OFF
                      + (vector - Q9M_EXCEPT_FIRST_VECTOR) * Q9M_EXCEPT_STRIDE);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSTrapImpl
// Description:  Bridge from the assembler entry of Q$STrap through the scratch cells.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSTrapImpl(void)
{
    long n = Q9M_StrapInstall(Q9M_GetU32(Q9_D_PROC),
                              Q9M_GetU32(Q9M_STRAP_SCRATCH_TABLE),
                              Q9M_GetU32(Q9M_STRAP_SCRATCH_STACK));

    if (n < 0) {
        Q9M_SetU32(Q9M_STRAP_SCRATCH_ERROR, Q9M_E_BPADDR);
        Q9M_SetU32(Q9M_STRAP_SCRATCH_OK, 0UL);
        return;
    }
    Q9M_SetU32(Q9M_STRAP_SCRATCH_COUNT, (Q9_u32)n);
    Q9M_SetU32(Q9M_STRAP_SCRATCH_OK, 1UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysExcDispatchImpl
// Description:  The handler selection of Q9M_ExcTrap as C code, for the host test. The kernel
//               itself does not call it: Q9M_ExcTrap looks the handler up in assembler, because
//               the stack check prologue of a C function does not work in exception context.
//               Both must use the same rule.
// Parameter:    none
// Return:       void; Q9M_STRAP_SCRATCH_JUMP receives the handler or 0
//-------------------------------------------------------------------------------------------------
void Q9M_SysExcDispatchImpl(void)
{
    Q9M_SetU32(Q9M_STRAP_SCRATCH_JUMP,
               Q9M_StrapHandlerFor(Q9M_GetU32(Q9_D_PROC),
                                   Q9M_GetU32(Q9M_STRAP_SCRATCH_VEC)));
}
