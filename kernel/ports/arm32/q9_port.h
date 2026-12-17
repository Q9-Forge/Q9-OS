#pragma once
#include "q9k_port_api.h"
#include "boot_memory.h"
#include "memory.h"
#include "q9k_console.h"
#include "q9errno.h"
#define Q9_PORT_NAME "ARM32"
#define Q9_PORT_MPU 0x41524dU
#define Q9X_TRAPFRAME_KERNEL_SIZE Q9X_TF_SIZE
#define Q9X_ARCH_SVC_VECTOR 0x80U

static inline uint32_t Q9X_IrqSave(void)
{
    uint32_t ps;
    __asm__ volatile("mrs %0,cpsr\n cpsid i" : "=r"(ps) :: "memory");
    return (ps & 128U) ? 0 : Q9X_EFLAGS_IF;
}
static inline void Q9X_IrqDisable(void) { __asm__ volatile("cpsid i" ::: "memory"); }
static inline void Q9X_IrqRestore(uint32_t flags)
{
    if (flags & Q9X_EFLAGS_IF) __asm__ volatile("cpsie i" ::: "memory");
}
static inline void Q9X_IrqWait(void)
{
    __asm__ volatile("cpsie i\n mcr p15,0,%0,c7,c0,4" :: "r"(0) : "memory");
}
static inline void Q9X_CpuWaitLocked(void) { Q9X_IrqWait(); Q9X_IrqDisable(); }
static inline void Q9X_CpuReschedule(void) { __asm__ volatile("svc #0x81" ::: "memory"); }
static inline void Q9X_PortInitializeFrame(Q9X_TrapFrame *f, uint32_t pc, uint32_t sp,
                                           uint32_t globals, int user)
{
    (void)globals;

    f->eip = pc;
    f->user_esp = sp;
    f->cpsr = user ? 0x50 : 0x5f; /* system mode, FIQ masked */
}
static inline uint32_t Q9X_PortPrepareKernelStack(uint32_t top, uint32_t arg,
                                                 uint32_t exit_stub, uint32_t *r0)
{
    (void)exit_stub;
    *r0 = arg;
    return top & ~7U;
}
static inline void Q9X_PortSetKernelReturn(Q9X_TrapFrame *f, uint32_t exit_stub)
{ f->lr = exit_stub; }
void Q9X_PortTrapInit(void);
void Q9X_PlatformBanner(void);
static inline uint32_t Q9X_PortMemoryInit(const struct q9_boot_memory *m)
{ (void)m; return Q9_ERR_OK; }
uint32_t Q9X_PlatformBindModules(void);
uint32_t Q9X_PlatformBindSystem(void);
static inline void Q9X_FilterServices(void) {}
static inline int Q9X_NativeReadable(uint32_t address, uint32_t size)
{ (void)address; (void)size; return 0; }
static inline int Q9X_PortLoadNative(uint8_t *p, uint32_t size, uint32_t granted,
                                    void *out, uint32_t *error)
{ (void)p; (void)size; (void)granted; (void)out; (void)error; zero_publish_code(); return 0; }
static inline void Q9X_PortReleaseNative(uint8_t *group) { (void)group; }

void zero_after_io(void);
#define Q9X_PORT_AFTER_IO zero_after_io
