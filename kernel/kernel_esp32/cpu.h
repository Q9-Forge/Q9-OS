/* Xtensa implementations of the CPU boundary used by Q9's existing C kernel.
 * cs/eflags in the shared service frame represent logical Q9 state, not x86
 * hardware on this target. The ESP32 does not provide ring-3 isolation. */
#ifndef Q9_ESP32_CPU_H
#define Q9_ESP32_CPU_H
#include <stddef.h>
#include "../kernel_common/q9x86_port_api.h"
#include "../kernel_common/q9x86_moddir.h"
static inline uint32_t Q9X_IrqSave(void)
{ uint32_t ps; __asm__ volatile("rsil %0, 15" : "=a"(ps) :: "memory"); return (ps & 15) ? 0 : Q9X_EFLAGS_IF; }
static inline void Q9X_IrqRestore(uint32_t flags)
{ if (flags & Q9X_EFLAGS_IF) { uint32_t ps=0; __asm__ volatile("wsr %0, ps; rsync" :: "a"(ps) : "memory"); } }
static inline void Q9X_IrqDisable(void)
{ (void)Q9X_IrqSave(); }
void Q9E_PlatformIdle(void);
static inline void Q9X_IrqWait(void)
{ Q9E_PlatformIdle(); }
static inline void Q9X_CpuWaitLocked(void)
{ Q9X_IrqWait(); Q9X_IrqDisable(); }
static inline void Q9X_CpuReschedule(void)
{ register uint32_t vector __asm__("a3")=0x81; __asm__ volatile("syscall" : "+a"(vector) :: "memory"); }
static inline uint32_t Q9E_CodeAddress(uint32_t address)
{ return address >= 0x3f400000U && address < 0x3f7f0000U ? address + 0x00cd0000U : address; }
void Q9E_TrapInit(void);
static inline void Q9X_PortTrapInit(void) { Q9E_TrapInit(); }
static inline uint32_t Q9X_PortMemoryInit(const struct q9_boot_memory *memory)
{
    extern uint32_t Q9E_CodeMemoryInit(const struct q9_boot_memory *);
    return Q9E_CodeMemoryInit(memory);
}
void Q9E_FilterServices(void);
int Q9E_NativeReadable(uint32_t address,uint32_t size);
uint32_t Q9E_BindKernel(void);
uint32_t Q9E_BindPlatform(void);
void Q9X_Out8(uint16_t port,uint8_t value);
uint8_t Q9X_In8(uint16_t port);
#define Q9X_TRAPFRAME_KERNEL_SIZE Q9X_TF_SIZE
#define Q9X_ARCH_SVC_VECTOR 0xFFU
static inline int Q9X_NativeReadable(uint32_t address,uint32_t size)
{ return Q9E_NativeReadable(address,size); }
static inline void Q9X_FilterServices(void)
{ Q9E_FilterServices(); }
static inline void Q9X_PortInitializeFrame(Q9X_TrapFrame *frame,
                                            uint32_t entry,
                                            uint32_t stack_pointer,
                                            uint32_t os_globals,
                                            int user_state)
{
    (void)user_state;
    frame->eip = Q9E_CodeAddress(entry);
    frame->user_esp = stack_pointer & ~15U;
    frame->ps = 0x10U;
    frame->threadptr = os_globals;
}
static inline uint32_t Q9X_PortPrepareKernelStack(uint32_t stack_top,
                                                  uint32_t argument,
                                                  uint32_t exit_stub,
                                                  uint32_t *initial_eax)
{
    (void)exit_stub;
    *initial_eax = argument;
    return stack_top;
}
static inline void Q9X_PortSetKernelReturn(Q9X_TrapFrame *frame,
                                           uint32_t exit_stub)
{ frame->a0 = Q9E_CodeAddress(exit_stub); }
static inline int Q9X_PortLoadNative(uint8_t *memory, uint32_t size,
                                      uint32_t granted, void *first_out,
                                      uint32_t *error)
{
    extern uint32_t Q9E_LoadNative(uint8_t *, uint32_t, size_t, Q9X_ModDirEntry **);
    *error = Q9E_LoadNative(memory, size, granted,
                            (Q9X_ModDirEntry **)first_out);
    return 1;
}
static inline void Q9X_PortReleaseNative(uint8_t *group)
{
    extern void Q9E_ReleaseNative(uint8_t *);
    Q9E_ReleaseNative(group);
}
#endif
