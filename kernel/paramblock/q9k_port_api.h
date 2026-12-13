/* Shared 32-bit Q9 CPU-visible ABI used by the x86 and Xtensa kernels. */
#ifndef Q9X86_PORT_API_H
#define Q9X86_PORT_API_H

/* Interrupt vector layout. */
#ifdef __ASSEMBLER__
#define Q9X_VEC_IRQ_BASE  0x40  /* IRQ0..15 -> vectors 0x40..0x4F, as on
                                   Q9/x86 (drivers use these numbers) */
#else
#define Q9X_VEC_IRQ_BASE  0x40U /* IRQ0..15 -> vectors 0x40..0x4F, as on
                                   Q9/x86 (drivers use these numbers) */
#endif
#define Q9X_VEC_IRQ_COUNT 16U

#define Q9X_EFLAGS_IF     0x00000200U   /* interrupt enable flag */
#define Q9X_EFLAGS_ID     0x00200000U   /* CPUID available flag */
#define Q9X_EFLAGS_BASE   0x00000002U   /* always-one bit */

#ifndef __ASSEMBLER__
#include <stdint.h>
#include "q9k_sel.h"
#include "q9k_frame.h"
#include "q9_port_frame.h"

/* CR0 value recorded in the frame of a new process (PE | ET | NE). */
#define Q9X_CR0_INITIAL   0x00000031U

/* Vector value marking a frame that was not built by an interrupt. */
#define Q9X_FRAME_SYNTHETIC 0xFFFFFFFFU

/* Software interrupt that does nothing but let a pending switch happen. */
#define Q9X_VEC_RESCHED   0x81U

/* Last target exception code and shared trap-handler interface. */
extern uint32_t Q9X_TrapErrorCode;
typedef void (*Q9X_TrapHandler)(Q9X_TrapFrame *frame);
void Q9X_TrapInit(void);
void Q9X_TrapSetHandler(uint8_t vector, Q9X_TrapHandler handler);
Q9X_TrapHandler Q9X_TrapGetHandler(uint8_t vector);
Q9X_TrapFrame *Q9X_IsrDispatch(Q9X_TrapFrame *frame);
void Q9X_Panic(const char *message, const Q9X_TrapFrame *frame);

/* Operations provided by each 32-bit port. */
void Q9X_GdtInit(void);
void Q9X_TssSetKernelStack(uint32_t esp0);
uint32_t Q9X_PlatformReset(void);
void Q9X_PicInit(void);
void Q9X_PicUnmask(uint8_t irq);
void Q9X_PicEoi(uint8_t irq);
void Q9X_PitInit(uint32_t hz);
void Q9X_GdtSetSysGlobals(uint32_t address);
uint32_t Q9X_NativeService(uint32_t routine, uint32_t data, uint8_t *block,
                           void *process, void *frame);
uint32_t Q9X_NativeModuleEntry(uint32_t entry, void *statics, void *globals);
uint32_t Q9X_NativeIrq(uint32_t entry, uint32_t statics, uint32_t eax_value,
                       void *frame, uint32_t vector);
void Q9X_NativeTrap(uint32_t entry, uint32_t statics, void *frame,
                    uint32_t words);
void Q9X_NativeTrapSetup(uint32_t routine, uint32_t statics, uint32_t trap,
                         uint32_t first, uint32_t second);
void Q9X_SysCallEntry(void);
void Q9X_HookNop(void);
void Q9X_HookUnknown(void);
void Q9X_TaskExitStub(void);
#endif
#endif
