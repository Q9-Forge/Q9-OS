//-------------------------------------------------------------------------------------------------
// File:         q9x86_selftest.c
//
// Description:  In-kernel power-on self test (test build only): vector stubs, arena, clock tick,
//               process switch, system calls.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_console.h"
#include "q9x86_cpu.h"
#include "q9x86_errno.h"
#include "q9x86_sysglob.h"
#include "q9x86_task.h"

#ifdef Q9X_SELFTEST

#define WAIT_LIMIT 500U         /* max. interrupts to wait for one step */

static volatile uint32_t seen_vector;
static volatile uint32_t seen_count;
static volatile uint32_t task_result;

//-------------------------------------------------------------------------------------------------
// Function:     record_vector
// Description:  Trap handler used by the vector test: record the vector number.
// Parameter:    Q9X_TrapFrame *frame             register frame
// Return:       void                             no return
//-------------------------------------------------------------------------------------------------
static void record_vector(Q9X_TrapFrame *frame)
{
    seen_vector = frame->vector;
    ++seen_count;
}

//-------------------------------------------------------------------------------------------------
// Function:     test_task
// Description:  Body of the test process: issue Q$ID and report the process ID.
// Parameter:    void *argument                   unused
// Return:       uint32_t                         exit status 0
//-------------------------------------------------------------------------------------------------
static uint32_t test_task(void *argument)
{
    uint8_t block[Q9X_PB_MAXSIZE] = { 0 };

    Q9X_PbPut16(block, Q9X_PB_CODE, Q9_SVC_ID);
    Q9X_PbPut16(block, Q9X_PB_EDITION, Q9X_SVC_EDITION);
    Q9X_PbPut32(block, Q9X_PB_ERROR, 0xFFFFFFFFU);  /* must be overwritten */
    Q9X_PbPut32(block, Q9X_PB_PARAMSIZE, sizeof(block));
    __asm__ volatile("int $0xFF" : : "a"(block), "c"(block) : "memory");
    if (Q9X_PbGet32(block, Q9X_PB_ERROR) == Q9_ERR_OK)
        task_result = (uint32_t)argument + Q9X_PbGet32(block, Q9X_ID_PROCID);
    return 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     fail
// Description:  Report a failed check.
// Parameter:    const char *what                 name of the check
// Return:       int                              always 1
//-------------------------------------------------------------------------------------------------
static int fail(const char *what)
{
    Q9X_KPrintf("Q9X: selftest FAILED: %s\n", what);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SelfTest
// Description:  Run the self test in the context of the system process. Interrupts are enabled
//               temporarily and disabled again before returning.
// Parameter:    void                             no parameter
// Return:       int                              0 when all checks passed, 1 otherwise.
//-------------------------------------------------------------------------------------------------
int Q9X_SelfTest(void)
{
    size_t free_before = Q9X_g.arena.free_size;
    size_t size = 100U;
    void *memory = NULL;
    uint16_t pid = 0U;
    uint32_t start;
    uint32_t i;

    /* 1. Vector stubs: low, middle and high software interrupts. The
     * kernel's own handler of vector 3 (breakpoints) is put back after. */
    Q9X_TrapHandler int3_handler = Q9X_TrapGetHandler(3U);

    Q9X_TrapSetHandler(3U, record_vector);
    Q9X_TrapSetHandler(0x80U, record_vector);
    Q9X_TrapSetHandler(0xF0U, record_vector);
    __asm__ volatile("int3");
    if (seen_vector != 3U)
        return fail("vector 3");
    __asm__ volatile("int $0x80");
    if (seen_vector != 0x80U)
        return fail("vector 0x80");
    __asm__ volatile("int $0xF0");
    if (seen_vector != 0xF0U || seen_count != 3U)
        return fail("vector 0xF0");
    Q9X_TrapSetHandler(3U, int3_handler);
    Q9X_TrapSetHandler(0x80U, 0);
    Q9X_TrapSetHandler(0xF0U, 0);

    /* 2. Arena: allocate, check rounding, free, compare the totals. */
    if (Q9X_ArenaAlloc(&Q9X_g.arena, &size, &memory) != Q9_ERR_OK ||
        size != 112U || ((uint32_t)memory & 15U) != 0U)
        return fail("arena alloc");
    if (Q9X_ArenaFree(&Q9X_g.arena, memory, size) != Q9_ERR_OK ||
        Q9X_g.arena.free_size != free_before)
        return fail("arena free");

    /* 3. Clock tick: the counter must advance while we wait. */
    start = Q9X_g.sched.ticks;
    for (i = 0U; i < WAIT_LIMIT && Q9X_g.sched.ticks < start + 3U; ++i)
        Q9X_IrqWait();
    Q9X_IrqDisable();
    if (Q9X_g.sched.ticks < start + 3U)
        return fail("clock tick");

    /* 4. Process switch and system call from a second process. */
    if (Q9X_TaskCreateKernel(test_task, (void *)0x1000, Q9X_CFG_PRIORITY,
                             4096U, "selftest", &pid) != Q9_ERR_OK)
        return fail("task create");
    for (i = 0U; i < WAIT_LIMIT && Q9X_g.forks != 0U; ++i) {
        Q9X_IrqWait();
        Q9X_IrqDisable();
        Q9X_TaskReap();
    }
    if (task_result != 0x1000U + pid || Q9X_g.forks != 0U)
        return fail("process switch");
    if (Q9X_g.arena.free_size != free_before)
        return fail("process memory leak");

    Q9X_KPrintf("Q9X: selftest passed (%u ticks, %u switches)\n",
                Q9X_g.sched.ticks, Q9X_g.switches);
    return 0;
}

#else

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SelfTest
// Description:  Release build: nothing to test.
// Parameter:    void                             no parameter
// Return:       int                              0 when all checks passed, 1 otherwise
//-------------------------------------------------------------------------------------------------
int Q9X_SelfTest(void)
{
    return 0;
}

#endif /* Q9X_SELFTEST */
