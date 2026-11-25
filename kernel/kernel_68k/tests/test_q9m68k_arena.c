//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_arena.c
//
// Description:  Host test of q9m68k_arena.c, end to end (the arena uses plain pointer casts). The
//               arena head and tail cells are fixed low addresses on the target and only 4 bytes
//               apart; they are redirected to two separate variables (Q9_u32 has 8 bytes on this
//               host).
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

#include <stdio.h>
#include <string.h>

// Head and tail as two separate test variables (see the file head).
static unsigned long g_fakeArenaHead;
static unsigned long g_fakeArenaTail;

#define Q9_D_ARENA 0  // unused: head and tail are redirected directly
#define Q9M_ARENA_HEAD ((unsigned long)&g_fakeArenaHead)
#define Q9M_ARENA_TAIL ((unsigned long)&g_fakeArenaTail)

// Q9M_IntLock/Q9M_IntUnlock are assembler functions on the target; on the host counting stubs
// track that every lock has exactly one unlock.
static int g_intLockDepth = 0;
static int g_intLockMaxDepth = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_IntLock
// Description:  Stub: counts the lock depth.
// Parameter:    none
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_IntLock(void)
{
    g_intLockDepth++;
    if (g_intLockDepth > g_intLockMaxDepth)
        g_intLockMaxDepth = g_intLockDepth;
    return 0x2000UL;  // made-up but realistic old SR value
}
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_IntUnlock
// Description:  Stub: counts the lock depth down.
// Parameter:    unsigned long savedSr
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_IntUnlock(unsigned long savedSr)
{
    (void)savedSr;
    g_intLockDepth--;
}

#include "q9m68k_arena.c"

static int failures = 0;

//-------------------------------------------------------------------------------------------------
// Function:     checkU32
// Description:  Compares a value with the expected one and counts failures.
// Parameter:    const char *label
//               Q9_u32 got
//               Q9_u32 want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkU32(const char *label, Q9_u32 got, Q9_u32 want)
{
    if (got == want) {
        printf("[OK]   %-55s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-55s = %lu (expected %lu)\n", label, (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     checkBool
// Description:  Compares a flag with the expected one and counts failures.
// Parameter:    const char *label
//               int got
//               int want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkBool(const char *label, int got, int want)
{
    if (got == want) {
        printf("[OK]   %-55s -> %d\n", label, got);
    } else {
        printf("[FAIL] %-55s -> %d (expected %d)\n", label, got, want);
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
    static unsigned char pool[1024];
    Q9_u32 poolBase = (Q9_u32)(unsigned long)pool;
    Q9_u32 a, b, c;

    g_fakeArenaHead = 0;
    g_fakeArenaTail = 0;
    memset(pool, 0xCC, sizeof(pool));  // canary pattern to notice access outside

    // Case 1: empty arena: allocation must fail (0)
    checkU32("allocation before ArenaInit (must fail)", Q9M_AllocMem(16), 0);

    Q9M_ArenaInit(poolBase, sizeof(pool));

    // Case 2: simple allocation lands at the pool start
    a = Q9M_AllocMem(16);
    checkU32("first allocation (16 bytes) == pool base", a, poolBase);

    // Case 3: the second allocation lies AFTER the first (the split worked)
    b = Q9M_AllocMem(32);
    checkBool("second allocation lies after the first", b > a, 1);
    checkBool("second allocation does not overlap the first (>= 16 bytes)", (b - a) >= 16, 1);

    // Case 4: sizes are rounded up to 16 bytes: a 1-byte request must not give an empty block.
    c = Q9M_AllocMem(1);
    checkBool("third allocation (1 byte, rounded up) lies after the second", c > b, 1);

    // Case 5: free and allocate again: the freed block is reused (LIFO, no coalescing needed).
    {
        Q9_u32 freed = Q9M_AllocMem(64);
        checkBool("fourth allocation succeeds", freed != 0, 1);
        Q9M_FreeMem(freed, 64);
        {
            Q9_u32 reused = Q9M_AllocMem(64);
            checkU32("after free: the same address is reused", reused, freed);
        }
    }

    // Case 6: exhaustion: a too large request fails cleanly (0).
    checkU32("too large request (2x pool size) fails cleanly", Q9M_AllocMem(sizeof(pool) * 2), 0);

    // Case 7: a normal allocation still works after the failure (free list undamaged).
    checkBool("normal allocation after the failure still works", Q9M_AllocMem(16) != 0, 1);

    // Case 8: Q9M_AllocLargest with two free blocks of different size finds the LARGER one and
    // hands it out completely.
    {
        Q9_u32 outSize = 0xDEADBEEF;
        Q9_u32 x, y, z, largest;

        g_fakeArenaHead = 0;
        g_fakeArenaTail = 0;
        memset(pool, 0xCC, sizeof(pool));
        Q9M_ArenaInit(poolBase, sizeof(pool));

        // Split the 1024-byte arena exactly into three parts (32+800+192, no rest that could be a
        // larger third fragment). Free x (small) and y (large): no coalescing, so they stay
        // separate free blocks. z stays allocated.
        x = Q9M_AllocMem(32);
        y = Q9M_AllocMem(800);
        z = Q9M_AllocMem(192);
        checkBool("C8 setup: all three allocations succeed",
                  (x != 0 && y != 0 && z != 0), 1);
        Q9M_FreeMem(x, 32);
        Q9M_FreeMem(y, 800);
        // z stays allocated on purpose.

        largest = Q9M_AllocLargest(&outSize);
        checkU32("Q9M_AllocLargest finds the LARGER free block (y, 800 bytes)", largest, y);
        checkU32("Q9M_AllocLargest returns the real (unrounded) block size", outSize, 800);

        // Only the small block (x, 32 bytes) is left: the next request must not return y again.
        {
            Q9_u32 outSize2 = 0xDEADBEEF;
            Q9_u32 second = Q9M_AllocLargest(&outSize2);
            checkU32("after taking it: only the small block (x) is found", second, x);
            checkU32("... with its real size (32 bytes)", outSize2, 32);
        }
    }

    // Case 9: Q9M_AllocLargest on an empty arena returns 0 and sets *outSize to 0.
    {
        Q9_u32 outSize = 0xDEADBEEF;
        Q9_u32 result;

        g_fakeArenaHead = 0;
        g_fakeArenaTail = 0;
        // No Q9M_ArenaInit: the arena stays empty (head = 0).

        result = Q9M_AllocLargest(&outSize);
        checkU32("Q9M_AllocLargest on an empty arena -> 0", result, 0);
        checkU32("... *outSize is set to 0", outSize, 0);
    }

    // Case 11: Q9M_AllocMem rounds up to 16 bytes but callers free with the UNROUNDED size;
    // Q9M_FreeMem must round the same way, else a too small node enters the free list and blocks
    // below 16 bytes get lost.
    {
        static unsigned char pool2[1024] __attribute__((aligned(16)));
        Q9_u32 base2 = (Q9_u32)(unsigned long)pool2;
        Q9_u32 big, tiny, again;

        g_fakeArenaHead = 0;
        g_fakeArenaTail = 0;
        Q9M_ArenaInit(base2, sizeof(pool2));
        big = Q9M_AllocMem(257);
        Q9M_FreeMem(big, 257);
        again = Q9M_AllocMem(257);
        checkU32("free with unrounded size (257): the same block is available again", again, big);
        tiny = Q9M_AllocMem(4);
        Q9M_FreeMem(tiny, 4);
        again = Q9M_AllocMem(4);
        checkU32("freeing a 4-byte block does not lose it", again, tiny);
    }

    // Case 10: lock balance: every lock above is matched by one unlock (depth back to 0) and the
    // allocator functions never nest (depth never above 1).
    checkU32("Q9M_IntLock/_Unlock calls are balanced (depth back to 0)",
             (Q9_u32)g_intLockDepth, 0);
    checkU32("Q9M_IntLock/_Unlock never nested (max. depth 1)",
             (Q9_u32)g_intLockMaxDepth, 1);

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
