#include "process.h"
#include "q9k64_arch.h"
#include "port_io.h"

extern uint64_t tss_descriptor[];
extern struct frame *q9a_exception(struct frame *,uint64_t);
extern struct frame *q9a_interrupt(struct frame *);
extern void q9a_kernel_fault(void) __attribute__((noreturn));
static struct q9k64_fault_state fault;
static uint8_t stack[65536] __attribute__((aligned(16)));
static struct __attribute__((packed)) {
    uint32_t reserved;
    uint64_t rsp0;
    uint8_t unused[90];
    uint16_t iomap;
} tss;
static struct gate {
    uint16_t low, selector, flags, mid;
    uint32_t high, zero;
} idt[256];

void q9k64_set_exception_vector(uintptr_t vectors)
{
    uintptr_t base=(uintptr_t)&tss;
    tss.rsp0=(uintptr_t)(stack+sizeof stack);
    tss.iomap=sizeof tss;
    tss_descriptor[0]=103 | ((base&0xffffff)<<16) | (UINT64_C(0x89)<<40) |
                      ((base&0xff000000)<<32);
    tss_descriptor[1]=base>>32;
    for(unsigned i=0;i<34;i++) {
        uintptr_t p=vectors+i*16;
        idt[i==33?128:i]=(struct gate){p,8,i==33?0xee00:0x8e00,p>>16,p>>32,0};
    }
    struct __attribute__((packed)) { uint16_t limit; uintptr_t base; }
        table={sizeof idt-1,(uintptr_t)idt};
    outb(0x21,255);
    outb(0xa1,255);
    __asm__ volatile("ltr %0; lidt %1"::"r"((uint16_t)40),"m"(table):"memory");
}

int q9k64_user_mode(uint64_t status) { return !(status>>63); }
int q9k64_is_syscall(uint64_t cause) { return cause==128; }
uint32_t q9k64_fault_code(uint64_t cause) { return (uint32_t)cause; }
const char *q9k64_fault_reason(uint32_t code)
{
    switch (code) {
    case 0x00: return "divide error";
    case 0x01: return "debug exception";
    case 0x03: return "breakpoint";
    case 0x04: return "overflow";
    case 0x05: return "bounds check";
    case 0x06: return "invalid opcode";
    case 0x07: return "device not available";
    case 0x0a: return "invalid task state";
    case 0x0b: return "segment not present";
    case 0x0c: return "stack segment fault";
    case 0x0d: return "general protection fault";
    case 0x0e: return "page fault";
    case 0x10: return "x87 floating-point exception";
    case 0x11: return "alignment check";
    case 0x13: return "SIMD floating-point exception";
    case 0x15: return "control protection fault";
    default: return "unknown exception";
    }
}
uint64_t q9k64_initial_user_status(void) { return 0x202; }
void q9k64_publish_code(const void *p,size_t n)
{
    (void)p; (void)n;
    __asm__ volatile("mfence; lfence":::"memory");
}
void q9k64_fault_read(struct q9k64_fault_state *s) { *s=fault; }
void q9k64_idle(void) { __asm__ volatile("pause"); }
void q9k64_halt(void) { for (;;) __asm__ volatile("cli; hlt"); }

struct trap {
    uint64_t regs[13],r15,r11,vector,error,rip,cs,flags,rsp,ss;
};
struct frame *pc_dispatch(const struct trap *t)
{
    static struct frame f;
    fault=(struct q9k64_fault_state){t->vector,0,t->rip};
    if(t->vector==14) __asm__ volatile("mov %%cr2,%0":"=r"(fault.address));
    if((t->cs&3)!=3) {
        if(t->vector!=32) q9a_kernel_fault();
        f.pstate=UINT64_C(1)<<63;
        return q9a_interrupt(&f);
    }
    for(unsigned i=0;i<13;i++) f.x[i]=t->regs[i];
    uint32_t lo,hi;
    __asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(0xc0000101U));
    f.x[28]=((uint64_t)hi<<32)|lo;
    f.x[27]=t->r15;
    f.x[30]=t->r11;
    f.sp=t->rsp;
    f.pc=t->rip;
    f.pstate=t->flags;
    return t->vector==32 ? q9a_interrupt(&f) : q9a_exception(&f,t->vector);
}
