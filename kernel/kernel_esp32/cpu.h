/* Xtensa implementations of the CPU boundary used by Q9's existing C kernel.
 * cs/eflags in the shared service frame represent logical Q9 state, not x86
 * hardware on this target. The ESP32 does not provide ring-3 isolation. */
#ifndef Q9_ESP32_CPU_H
#define Q9_ESP32_CPU_H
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
void Q9E_FilterServices(void);
uint32_t Q9E_BindKernel(void);
uint32_t Q9E_BindPlatform(void);
void Q9X_Out8(uint16_t port,uint8_t value);
uint8_t Q9X_In8(uint16_t port);
#endif
