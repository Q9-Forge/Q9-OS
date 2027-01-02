/* RV64 M-mode implementation of the shared 64-bit kernel CPU boundary. */
#include "../../native/q9k64_arch.h"

static uint32_t fdt_be32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }

static uint64_t fdt_timebase(const void *tree)
{
    const unsigned char *p=tree;
    if (!p || fdt_be32(p)!=0xd00dfeedU) return 0;
    uint32_t total=fdt_be32(p+4),structure=fdt_be32(p+8),strings=fdt_be32(p+12);
    uint32_t strings_size=fdt_be32(p+32),structure_size=fdt_be32(p+36);
    if(total<40 || structure>total || structure_size>total-structure ||
       strings>total || strings_size>total-strings) return 0;
    uint32_t at=structure,end=structure+structure_size;
    while(at+4<=end) {
        uint32_t token=fdt_be32(p+at);at+=4;
        if(token==1) {
            while(at<end && p[at]) at++;
            if(at==end) return 0;
            at=(at+4)&~3U;
        } else if(token==2 || token==4) {
            continue;
        } else if(token==3) {
            if(end-at<8) return 0;
            uint32_t length=fdt_be32(p+at),nameoff=fdt_be32(p+at+4);at+=8;
            if(length>end-at || nameoff>=strings_size) return 0;
            const char *name=(const char *)p+strings+nameoff;
            static const char wanted[]="timebase-frequency";
            unsigned int i=0;
            while(i<sizeof(wanted)-1 && name[i]==wanted[i]) i++;
            if(i==sizeof(wanted)-1 && !name[i]) {
                if(length!=4) return 0;
                return fdt_be32(p+at);
            }
            at=(at+length+3)&~3U;
        } else if(token==9) break;
        else return 0;
    }
    return 0;
}

int q9k64_cpu_initialize(void)
{
    uint64_t misa;
    __asm__ volatile("csrr %0, misa" : "=r"(misa));
    if ((misa >> 62) != 2) return 0; /* XLEN must be 64. */
    /* `-bios none` leaves PMP untouched. Give Q9 U-mode processes access to
       the physical RAM and MMIO map before the first MRET. */
    uint64_t pmpaddr = UINT64_MAX;
    uint64_t pmpcfg = 0x1fU; /* NAPOT, read/write/execute, whole address space. */
    __asm__ volatile("csrw pmpaddr0, %0; csrw pmpcfg0, %1"
                     : : "r"(pmpaddr), "r"(pmpcfg) : "memory");
    /* Allow U-mode drivers to read the architectural time counter. */
    uintptr_t counter_access = 2U;
    __asm__ volatile("csrs mcounteren, %0" : : "r"(counter_access) : "memory");
    __asm__ volatile("csrci mstatus, 8" ::: "memory");
    return 1;
}

int q9k64_user_mode(uint64_t status) { return (status & (UINT64_C(3)<<11)) == 0; }
int q9k64_is_syscall(uint64_t cause) { return cause == 8U; }
uint32_t q9k64_fault_code(uint64_t cause) { return (uint32_t)cause; }
const char *q9k64_fault_reason(uint32_t code)
{
    switch (code) {
    case 0x00: return "instruction address misaligned";
    case 0x01: return "instruction access fault";
    case 0x02: return "illegal instruction";
    case 0x03: return "breakpoint";
    case 0x04: return "load address misaligned";
    case 0x05: return "load access fault";
    case 0x06: return "store address misaligned";
    case 0x07: return "store access fault";
    case 0x0c: return "instruction page fault";
    case 0x0d: return "load page fault";
    case 0x0f: return "store page fault";
    default: return "unknown exception";
    }
}
uint64_t q9k64_initial_user_status(void) { return UINT64_C(1)<<7; }

uint64_t q9k64_counter(void)
{ uint64_t value; __asm__ volatile("rdtime %0" : "=r"(value)); return value; }

uint64_t q9k64_counter_frequency(const void *firmware_tree)
{ return fdt_timebase(firmware_tree); }

void q9k64_publish_code(const void *address, size_t size)
{
    (void)address; (void)size;
    __asm__ volatile("fence.i" ::: "memory");
}

void q9k64_set_exception_vector(uintptr_t address)
{ __asm__ volatile("csrw mtvec, %0" : : "r"(address) : "memory"); }

void q9k64_fault_read(struct q9k64_fault_state *state)
{
    __asm__ volatile("csrr %0, mcause" : "=r"(state->cause));
    __asm__ volatile("csrr %0, mtval" : "=r"(state->address));
    __asm__ volatile("csrr %0, mepc" : "=r"(state->pc));
}

void q9k64_idle(void) { __asm__ volatile("wfi" ::: "memory"); }
void q9k64_halt(void) { for (;;) __asm__ volatile("wfi" ::: "memory"); }
