//-------------------------------------------------------------------------------------------------
// File:         q9k_osproc.h
//
// Description:  Field offsets of the process descriptor and the process data record in the layout
//               of Q9/x86. Every process owns one of each; system modules see only these.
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

#ifndef Q9X86_OSPROC_H
#define Q9X86_OSPROC_H

/*
 * Only the fields listed here are maintained; the rest of both blocks
 * is zero. The part allocated here covers all fields known to be read by
 * system modules.
 */
#define Q9X_OD_SIZE          0x0200U    /* bytes allocated per descriptor */
#define Q9X_OD_ID            0x0004U    /* u32 process ID */
#define Q9X_OD_PARENT        0x0008U    /* u32 parent process ID */
#define Q9X_OD_DATA          0x0014U    /* u32 address of the process data */
#define Q9X_OD_PRIORITY      0x001CU    /* u16 priority */
#define Q9X_OD_AGE           0x001EU    /* u16 age */
#define Q9X_OD_SCHED         0x0020U    /* u32 scheduling constant */
#define Q9X_OD_STATE         0x0024U    /* u32 state flags (Q9X_ODS_*) */
#define Q9X_OD_QUEUE         0x0028U    /* u32 queue character */
#define Q9X_OD_START         0x003CU    /* u32 system time (s) at creation */
#define Q9X_OD_USER_TICKS    0x0040U    /* u32 ticks spent in user state */
#define Q9X_OD_SYSTEM_TICKS  0x0044U    /* u32 ticks spent in system state */
#define Q9X_OD_START_TICKS   0x0048U    /* u32 monotonic uptime ticks at creation */
#define Q9X_OD_QUEUE_NEXT    0x004CU    /* u32 next process in a wait queue
                                           (semaphores) */
#define Q9X_OD_QUEUE_PREV    0x0050U    /* u32 previous process there */
#define Q9X_OD_LOCK_NEXT     0x0054U    /* u32 next waiter on a kernel lock */
#define Q9X_OD_SIG_MASK      0x0086U    /* u16 signal mask level */
#define Q9X_OD_LOCK_PREV     0x0058U    /* u32 previous waiter on that lock */
#define Q9X_OD_LAST_SVC      0x00B4U    /* u32 last service code (user state) */
#define Q9X_OD_F_CALLS       0x00B8U    /* u32 kernel calls from user state */
#define Q9X_OD_I_CALLS       0x00BCU    /* u32 I/O calls from user state */

/* Live total: process image, kernel stack, descriptor/data records and
 * SRqMem blocks. Shared modules, global tables and IOMan resources excluded. */
#define Q9X_OD_OWNED_MEMORY 0x00C0U

/* State flags. */
#define Q9X_ODS_DEAD         0x00000001U
#define Q9X_ODS_SYSTEM       0x00000080U /* sticky/supervisor-state process */

/* Queue characters. */
#define Q9X_ODQ_ACTIVE       'a'
#define Q9X_ODQ_SLEEP        's'
#define Q9X_ODQ_WAIT         'w'
#define Q9X_ODQ_DEAD         '-'
#define Q9X_ODQ_RUNNING      '*'
#define Q9X_ODQ_SUSPEND      'z'        /* suspended (Q$Sspd) */
#define Q9X_ODQ_DEBUG        'd'        /* waits for its debugger (Q$Dexec) */

#define Q9X_PDA_SIZE         0x0480U    /* bytes of the process data record */
#define Q9X_PDA_MAIN_ID      0x0004U    /* u32 ID of the main process */
#define Q9X_PDA_USER         0x0008U    /* u32 group.user (0 = superuser) */
#define Q9X_PDA_MODULE       0x000CU    /* u32 primary module */
#define Q9X_PDA_EXEC_DIR     0x0018U    /* u32 execution module directory */
#define Q9X_PDA_DATA_DIR     0x001CU    /* u32 data module directory */
#define Q9X_PDA_IO           0x0024U    /* u32 I/O data record (owned by IOMan) */
#define Q9X_PDA_EXIT_STATUS  0x0034U    /* u32 exit status */
#define Q9X_PDA_MEM_TABLE    0x0050U    /* first block of the table of owned
                                           memory: u32 size of the block,
                                           u32 next block, then (address,
                                           size) pairs */
#define Q9X_PDA_MEM_TABLE_SIZE 0x0100U
#define Q9X_PDA_THREADS      0x01F0U    /* u32 number of threads */
#define Q9X_PDA_EXC_ROUTINES 0x0278U    /* u32[16] exception routines (Q$Strap) */
#define Q9X_PDA_EXC_STACKS   0x02B8U    /* u32[16] their exception stacks */
#define Q9X_PDA_EXC_COUNT    16U
#define Q9X_PDA_STATICS      0x003CU    /* u32 static storage of the process
                                           (unbiased) [PROVISIONAL: used as the
                                           base a trap handler without own
                                           memory works on] */
#define Q9X_PDA_LIB_MODULES  0x0300U    /* u32[16] subroutine libraries (Q$Slink) */
#define Q9X_PDA_LIB_STATICS  0x0340U    /* u32[16] their data pointers (with bias) */
#define Q9X_PDA_TRAP_MODULES 0x0380U    /* u32[16] trap handler modules (Q$Tlink) */
#define Q9X_PDA_TRAP_STATICS 0x03C0U    /* u32[16] their statics (with bias) */
#define Q9X_PDA_TRAP_MEMORY  0x0400U    /* u32[16] memory allocated for them */
#define Q9X_PDA_TRAP_COUNT   16U

#endif /* Q9X86_OSPROC_H */
