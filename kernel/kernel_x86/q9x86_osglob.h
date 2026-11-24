//-------------------------------------------------------------------------------------------------
// File:         q9x86_osglob.h
//
// Description:  Field offsets of the system globals block in the layout of Q9/x86. System modules
//               reach this block through FS:[0] and read or call into it directly.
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

#ifndef Q9X86_OSGLOB_H
#define Q9X86_OSGLOB_H

/*
 * Only the fields listed here are maintained by the kernel; everything
 * else in the block is zero. Names are our own. Process descriptors are
 * in the layout of q9x86_osproc.h.
 */
#define Q9X_OG_SIZE          0x1B60U    /* size of the block */

#define Q9X_OG_INIT_DONE     0x0000U    /* u16 0x4AFC once coldstart is done */
#define Q9X_OG_MIN_PRIORITY  0x002AU    /* u16 minimum executable priority */
#define Q9X_OG_MAX_AGE       0x002CU    /* u16 maximum age, 0 = unlimited */
#define Q9X_OG_MAX_SIGNALS   0x002EU    /* u16 default signal queue size */
#define Q9X_OG_NUM_SERVICES  0x0030U    /* u16 number of service slots */
#define Q9X_OG_MIN_BLOCK     0x0038U    /* u32 minimum allocation block */
#define Q9X_OG_MIN_ALIGN     0x003CU    /* u32 allocation alignment unit */
#define Q9X_OG_TICKS_LEFT    0x0048U    /* u16 ticks until the next second */
#define Q9X_OG_TICKS_SEC     0x004AU    /* u16 clock ticks per second */
#define Q9X_OG_SLICE         0x004EU    /* u16 time slice length in ticks */
#define Q9X_OG_SECONDS       0x0054U    /* u32 system time in seconds (Q$Time) */
#define Q9X_OG_UPTIME_TICKS  0x0058U    /* u32 tick counter */
#define Q9X_OG_EVENT_SEQ     0x0064U    /* u32 sequence part of event IDs */
#define Q9X_OG_EVENT_TABLE   0x0070U    /* u32 event table: slot count, then one
                                           entry per slot (odd = free) */
#define Q9X_OG_INIT_MODULE   0x0068U    /* u32 address of the init module */
#define Q9X_OG_MODULE_DIR    0x0074U    /* u32 root module directory node */
#define Q9X_OG_MODULE_TREE   0x0078U    /* u32 root of the module address tree */
#define Q9X_OG_PROC_TABLE    0x007CU    /* u32 process table: count, then the
                                           descriptor of process 1, 2, ... */
#define Q9X_OG_CUR_PROC      0x0080U    /* u32 current process descriptor */
#define Q9X_OG_SYS_PROC      0x0084U    /* u32 system process descriptor */
#define Q9X_OG_SVC_SYSTEM    0x08F8U    /* u32 service table, system state */
#define Q9X_OG_SVC_USER      0x08FCU    /* u32 service table, user state */

/* Function pointers that system modules may call. */
#define Q9X_OG_HOOK_BOOT     0x0A00U    /* boot hook: no operation */
#define Q9X_OG_HOOK_SETREGS  0x0A14U    /* after a register frame copy: QErr$UnkSvc */
#define Q9X_OG_HOOK_MAP      0x0A28U    /* map memory for a process: no-op */
#define Q9X_OG_HOOK_UNMAP    0x0A2CU    /* unmap memory: no-op */
#define Q9X_OG_HOOK_MMU_SW   0x0A30U    /* switch address space: no-op */
#define Q9X_OG_HOOK_MMU_REL  0x0A34U    /* release address space: no-op */
#define Q9X_OG_HOOK_ACCESS   0x0A38U    /* check user buffer access: QErr$UnkSvc */
#define Q9X_OG_HOOK_FLUSH    0x0A50U    /* flush caches: no-op */
#define Q9X_OG_SYSCALL       0x0A8CU    /* service entry for system state */
#define Q9X_OG_HOOK_A98      0x0A98U    /* hook: no operation */
#define Q9X_OG_IRQ_TABLE_PTR 0x0A90U    /* u32 address of the IRQ table below */
#define Q9X_OG_SYSVAR_LIMIT  0x0B10U    /* Q$Getsys/Q$Setsys: highest offset */
#define Q9X_OG_IRQ_TABLE     0x0B18U    /* u32[256] Q$Irq routine list per vector */
#define Q9X_IRQ_VECTORS      256U

/*
 * Q$Irq list node (14 bytes, fields not aligned). Every list is sorted
 * by priority and ends with a node of priority Q9X_IRQN_LAST.
 */
#define Q9X_IRQN_ENTRY       0x00U      /* u32 routine */
#define Q9X_IRQN_STATICS     0x04U      /* u32 statics passed in EBX */
#define Q9X_IRQN_PRIORITY    0x08U      /* u16 0 = exclusive, low = first */
#define Q9X_IRQN_NEXT        0x0AU      /* u32 next node, 0 = end */
#define Q9X_IRQN_SIZE        0x0EU
#define Q9X_IRQN_LAST        0xFFFFU    /* priority of the end node */

#define Q9X_OG_INIT_DONE_VALUE 0x4AFCU

#endif /* Q9X86_OSGLOB_H */
