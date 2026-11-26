//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_icpt.c
//
// Description:  Host test of intercept routine execution, Q$RTE and Q$SigReset (q9m68k_icpt.c):
//               stacking and restoring the process frames; one frame too many or too few sends the
//               process anywhere.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-26| 0.11| Return frame cases: switch inside the routine, link word, Q$SigReset     | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <string.h>

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

static unsigned char g_cells[0x200];
#define CELL(off) ((unsigned long)(g_cells + (off)))

#define Q9_D_PROC              CELL(0x000)
#define Q9M_ICPT_SCRATCH_OK    CELL(0x020)
#define Q9M_ICPT_SCRATCH_ERROR CELL(0x040)
#define Q9M_ICPT_SCRATCH_DEPTH CELL(0x060)

// Descriptor offsets widened for the test.
#define Q9M_PROCDESC_SAVEDSP_OFF   0x08UL
#define Q9M_PROCDESC_SIGNAL_OFF    0x20UL
#define Q9M_PROCDESC_SIGVEC_OFF    0x28UL
#define Q9M_PROCDESC_SIGDAT_OFF    0x30UL
#define Q9M_PROCDESC_ICPTDEPTH_OFF 0x38UL
#define Q9M_PROCDESC_ICPTFRAME_OFF 0x40UL

// The frame keeps its REAL size (15 registers of 4 bytes plus 8 bytes exception frame):
// Q9M_Set/GetFrameReg work byte by byte and fit on any host.
static unsigned long g_frameRegs[32][15];
static unsigned char g_stack[2048];

// 16 bytes of slack at the top: the host reads a 32-bit cell as unsigned long (8 bytes), and the
// PC of the top frame must not be read from behind the stack.
#define STACKTOP ((Q9_u32)(unsigned long)(g_stack + sizeof g_stack - 16))

// Copies of the two frame accessors of q9m68k_firstproc.c (byte by byte, as in the kernel).
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SetFrameReg
// Description:  Writes a register of a saved register set.
// Parameter:    Q9_u32 frameBase
//               Q9_u32 regIndex
//               Q9_u32 value
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SetFrameReg(Q9_u32 frameBase, Q9_u32 regIndex, Q9_u32 value)
{
    volatile unsigned char *p = (volatile unsigned char *)(frameBase + regIndex * 4UL);
    p[0] = (unsigned char)(value >> 24); p[1] = (unsigned char)(value >> 16);
    p[2] = (unsigned char)(value >> 8);  p[3] = (unsigned char)value;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_GetFrameReg
// Description:  Reads a register of a saved register set.
// Parameter:    Q9_u32 frameBase
//               Q9_u32 regIndex
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_GetFrameReg(Q9_u32 frameBase, Q9_u32 regIndex)
{
    volatile unsigned char *p = (volatile unsigned char *)(frameBase + regIndex * 4UL);
    return ((Q9_u32)p[0] << 24) | ((Q9_u32)p[1] << 16)
         | ((Q9_u32)p[2] << 8) | (Q9_u32)p[3];
}

// The link word holds a 32-bit stack address on the 68k; host addresses are wider, so the test
// stores it relative to its stack (0 stays 0), still in the same 4 bytes on the stack.
#define Q9M_TEST_STACKBASE ((Q9_u32)(unsigned long)g_stack)
#define Q9M_IcptSetLink(frame, value)     Q9M_SetFrameReg((frame) - 4UL, 0UL, (value) ? (value) - Q9M_TEST_STACKBASE + 1UL : 0UL)
#define Q9M_IcptGetLink(frame)     (Q9M_GetFrameReg((frame) - 4UL, 0UL) ?      Q9M_GetFrameReg((frame) - 4UL, 0UL) + Q9M_TEST_STACKBASE - 1UL : 0UL)

#include "q9m68k_icpt.c"

static int failures;
static unsigned char g_desc[256];
#define DESC ((Q9_u32)(unsigned long)g_desc)
#define VECTOR 0x12340000UL
#define SIGDAT 0x55660000UL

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
    if (got == want) {
        printf("[OK]   %-62s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-62s = %lu (expected %lu)\n", label,
               (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     checkHex
// Description:  Like check, prints in hex.
// Parameter:    const char *label
//               Q9_u32 got
//               Q9_u32 want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkHex(const char *label, Q9_u32 got, Q9_u32 want)
{
    if (got == want) {
        printf("[OK]   %-62s = 0x%lx\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-62s = 0x%lx (expected 0x%lx)\n", label,
               (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

// A process with a valid frame, an intercept routine and known main program registers.
//-------------------------------------------------------------------------------------------------
// Function:     setup
// Description:  Sets up the test process and returns its frame.
// Parameter:    none
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
static Q9_u32 setup(void)
{
    Q9_u32 frame = STACKTOP - Q9M_FAKEFRAME_SIZE;
    Q9_u32 i;

    memset(g_cells, 0, sizeof g_cells);
    memset(g_desc, 0, sizeof g_desc);
    memset(g_stack, 0, sizeof g_stack);
    memset(g_frameRegs, 0, sizeof g_frameRegs);

    for (i = 0UL; i < 15UL; i++)
        Q9M_SetFrameReg(frame, i, 0xA0000000UL + i);
    Q9M_SetU16(frame + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_SR_OFF, 0x2000);
    Q9M_SetU32(frame + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF, 0xDEAD0000UL);

    Q9M_SetU32(Q9_D_PROC, DESC);
    Q9M_SetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF, frame);
    Q9M_SetU32(DESC + Q9M_PROCDESC_SIGVEC_OFF, VECTOR);
    Q9M_SetU32(DESC + Q9M_PROCDESC_SIGDAT_OFF, SIGDAT);
    return frame;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9_u32 mainFrame, icptFrame;
    Q9_u16 err;

    printf("== Intercept execution, Q$RTE and Q$SigReset ==\n");

    // Delivery
    mainFrame = setup();
    check("a signal is delivered",
          (Q9_u32)Q9M_IcptDeliver(DESC, 3), 1);
    icptFrame = Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF);
    check("the new frame lies one frame and the link word deeper",
          mainFrame - icptFrame, Q9M_ICPT_FRAME_GAP);
    check("the main program frame is the return frame",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ICPTFRAME_OFF), mainFrame);
    check("the depth is 1", Q9M_GetU32(DESC + Q9M_PROCDESC_ICPTDEPTH_OFF), 1);

    // What the routine finds: signal code and data area.
    check("D1 holds the signal code", Q9M_GetFrameReg(icptFrame, 1), 3);
    checkHex("A6 holds the data area", Q9M_GetFrameReg(icptFrame, 14), SIGDAT);
    checkHex("the entry is the routine",
             Q9M_GetU32(icptFrame + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF),
             VECTOR);

    // The main program frame stays untouched (Q$RTE needs it).
    checkHex("the main program frame stays unchanged",
             Q9M_GetU32(mainFrame + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF),
             0xDEAD0000UL);
    checkHex("with its registers", Q9M_GetFrameReg(mainFrame, 5), 0xA0000005UL);

    // The other registers are taken from the main program (undefined is not garbage).
    checkHex("unused registers are taken over, not random",
             Q9M_GetFrameReg(icptFrame, 5), 0xA0000005UL);

    // The signal is taken: if it stayed, the routine would run again for it at the next Q$RTE.
    check("the pending signal is cleared",
          (Q9_u32)Q9M_GetU16(DESC + Q9M_PROCDESC_SIGNAL_OFF), 0);

    // Q$RTE
    err = 0;
    check("Q$RTE returns", (Q9_u32)Q9M_IcptReturn(DESC, &err), 1);
    check("and restores the main program frame",
          Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF), mainFrame);
    check("the depth is 0 again",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ICPTDEPTH_OFF), 0);
    check("and no return frame is left",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ICPTFRAME_OFF), 0);

    // The routine is switched away (timer, blocking call) with data on its stack: the saved SP
    // then lies deeper than the routine's frame. Q$RTE must still find the main program.
    mainFrame = setup();
    Q9M_IcptDeliver(DESC, 3);
    Q9M_SetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF,
               Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF) - 40UL);
    err = 0;
    check("Q$RTE after a switch inside the routine returns",
          (Q9_u32)Q9M_IcptReturn(DESC, &err), 1);
    check("to the main program frame, not to saved SP + 68",
          Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF), mainFrame);

    // The same with a second signal delivered while the routine is switched away.
    mainFrame = setup();
    Q9M_IcptDeliver(DESC, 3);
    icptFrame = Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF) - 40UL;
    Q9M_SetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF, icptFrame);
    Q9M_IcptDeliver(DESC, 4);
    err = 0;
    Q9M_IcptReturn(DESC, &err);
    check("nested: the first Q$RTE returns to the switched routine",
          Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF), icptFrame);
    Q9M_IcptReturn(DESC, &err);
    check("nested: the second to the main program",
          Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF), mainFrame);

    // Nesting: a signal during the routine
    mainFrame = setup();
    Q9M_IcptDeliver(DESC, 3);
    icptFrame = Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF);
    Q9M_IcptDeliver(DESC, 4);
    check("a second signal stacks another frame",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ICPTDEPTH_OFF), 2);
    check("again one frame and the link word deeper",
          icptFrame - Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF),
          Q9M_ICPT_FRAME_GAP);
    check("with the new signal code",
          Q9M_GetFrameReg(Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF), 1), 4);

    err = 0;
    Q9M_IcptReturn(DESC, &err);
    check("the first Q$RTE returns to the outer routine",
          Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF), icptFrame);
    Q9M_IcptReturn(DESC, &err);
    check("the second to the main program",
          Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF), mainFrame);

    // Q$RTE with a signal still pending
    mainFrame = setup();
    Q9M_IcptDeliver(DESC, 3);
    Q9M_SetU16(DESC + Q9M_PROCDESC_SIGNAL_OFF, 9);  // arrived meanwhile
    err = 0;
    Q9M_IcptReturn(DESC, &err);
    check("with a pending signal the routine runs again",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ICPTDEPTH_OFF), 1);
    check("with the new signal code",
          Q9M_GetFrameReg(Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF), 1), 9);
    check("instead of returning to the main program",
          (Q9_u32)(Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF) != mainFrame), 1);

    // When NOT to deliver
    setup();
    Q9M_SetU32(DESC + Q9M_PROCDESC_SIGVEC_OFF, 0);
    check("without a routine nothing is delivered",
          (Q9_u32)Q9M_IcptDeliver(DESC, 3), 0);
    check("and nothing stacked",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ICPTDEPTH_OFF), 0);

    setup();
    Q9M_SetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF, 0);
    check("without a saved state nothing is delivered",
          (Q9_u32)Q9M_IcptDeliver(DESC, 3), 0);

    check("a null descriptor is refused",
          (Q9_u32)Q9M_IcptDeliver(0, 3), 0);

    // Q$RTE without intercept: the dangerous case (removing a frame here would lose the main
    // program's own state).
    mainFrame = setup();
    err = 0;
    check("Q$RTE without intercept is refused",
          (Q9_u32)Q9M_IcptReturn(DESC, &err), 0);
    check("with $D2", (Q9_u32)err, 0xD2);
    check("and leaves the main program frame",
          Q9M_GetU32(DESC + Q9M_PROCDESC_SAVEDSP_OFF), mainFrame);

    // Q$SigReset
    setup();
    Q9M_IcptDeliver(DESC, 3);
    Q9M_IcptDeliver(DESC, 4);
    Q9M_IcptReset(DESC);
    check("Q$SigReset clears the context stack",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ICPTDEPTH_OFF), 0);
    check("and the return frame",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ICPTFRAME_OFF), 0);
    err = 0;
    check("afterwards a Q$RTE is refused",
          (Q9_u32)Q9M_IcptReturn(DESC, &err), 0);

    // Q$SigReset has no error case.
    setup();
    Q9M_IcptReset(DESC);
    check("Q$SigReset without an open intercept is fine",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ICPTDEPTH_OFF), 0);

    // The bridges
    setup();
    Q9M_IcptDeliver(DESC, 3);
    Q9M_SysRTEImpl();
    check("bridge Q$RTE reports success", Q9M_GetU32(Q9M_ICPT_SCRATCH_OK), 1);
    check("and the remaining depth", Q9M_GetU32(Q9M_ICPT_SCRATCH_DEPTH), 0);

    Q9M_SysRTEImpl();
    check("a second Q$RTE is refused", Q9M_GetU32(Q9M_ICPT_SCRATCH_OK), 0);
    check("with $D2", Q9M_GetU32(Q9M_ICPT_SCRATCH_ERROR), 0xD2);

    setup();
    Q9M_IcptDeliver(DESC, 3);
    Q9M_SysSigResetImpl();
    check("bridge Q$SigReset reports success", Q9M_GetU32(Q9M_ICPT_SCRATCH_OK), 1);
    check("and depth 0", Q9M_GetU32(Q9M_ICPT_SCRATCH_DEPTH), 0);

    printf("\n%s\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failures ? 1 : 0;
}
