/* Pi SD bootstrap reads a raw bootfile; the embedded path supports recovery/QEMU. */
#include "../../../core/boot_output.h"
#include <stdint.h>
#include <stddef.h>
#include "../../../native/boot_info.h"
#include "../../../native/boot_timing.h"
#if !defined(Q9A_SD_BOOT) && !defined(Q9A_RAW_BOOT)
#include "../../../native/abi.h"
#include "../../../core/module_format.h"
#include "../../../core/module_bytes.h"
#endif
#include "../platform.h"
extern int q9_boot_environment(struct q9a_boot_environment *,const void *,const struct q9a_boot_info *);
static struct q9a_boot_environment environment;
#ifdef Q9A_BOARD_PI400
static unsigned char firmware_tree[256*1024] __attribute__((aligned(16)));
extern void q9_pi_video_init(void);
extern void q9_pi_video_put(unsigned char);
#endif
#if !defined(Q9A_SD_BOOT) && !defined(Q9A_RAW_BOOT)
extern const uint64_t q9boot_kernel_profile[2];
extern const struct q9a_boot_info q9a_boot_info;
extern const uint8_t q9boot_kernel[], q9boot_kernel_end[];
#elif defined(Q9A_SD_BOOT)
extern const char *q9_boot_sd(struct q9a_boot_info *,void *,size_t);
#endif
#ifndef Q9A_BOARD_PI400
/* QEMU virt leaves x0 zero for ELF images; its device tree, when it fits below
 * the loader, is at the start of RAM. environment.c validates it. */
static const void *const firmware_tree=(const void *)(uintptr_t)Q9A_FIRMWARE_TREE_ADDRESS;
#endif
#define KERNEL_ADDRESS ((uint64_t)Q9A_KERNEL_ADDRESS)
#define RAM_END ((uint64_t)Q9A_RAM_END)

static void early_put(unsigned char ch)
{
#ifdef Q9A_BOARD_PI400
    q9_pi_video_put(ch);
#endif
    volatile uint32_t *data=(void *)(uintptr_t)Q9A_UART_BASE;
    volatile uint32_t *flags=(void *)(uintptr_t)(Q9A_UART_BASE+0x18);
    while(*flags&(1U<<5)) {}
    *data=ch;
}
static void put(const char *s) { while(*s) early_put((unsigned char)*s++); }

#if !defined(Q9A_SD_BOOT) && !defined(Q9A_RAW_BOOT)
static void fail(void) __attribute__((noreturn));
static void fail(void)
{
    put("Q9 boot: invalid kernel system module\r\n");
    for (;;) __asm__ volatile("wfe");
}
#endif
#if Q9_BOOT_TIMING && defined(Q9A_SD_BOOT)
/* Record first and print after measurement so framebuffer I/O does not
 * contribute to SD timings. Never wait on an unconfigured debug UART. */
static void video_text(const char *s) { while (*s) q9_pi_video_put(*s++); }
void q9boot_main(const void *firmware_dtb, uint64_t entry)
#else
void q9boot_main(const void *firmware_dtb)
#endif
{
    (void)firmware_dtb;
#ifdef Q9A_BOARD_PI400
    const unsigned char *dt=firmware_dtb;
    if((uintptr_t)dt>=0x1000 && (uintptr_t)dt<0x40000000-40 && !((uintptr_t)dt&7) &&
       dt[0]==0xd0 && dt[1]==0x0d && dt[2]==0xfe && dt[3]==0xed) {
        unsigned size=(unsigned)dt[4]<<24|(unsigned)dt[5]<<16|(unsigned)dt[6]<<8|dt[7];
        if(size>=40 && size<=sizeof(firmware_tree) && size<=0x40000000-(uintptr_t)dt)
            for(unsigned i=0;i<size;i++) firmware_tree[i]=dt[i];
    }
#if Q9A_PI_RECOVERY
    /* If USB/kernel initialization fails, reset into normal Linux after 15 s. */
    *(volatile uint32_t *)(uintptr_t)0xfe100024=0x5a000000|(15U*65536);
    *(volatile uint32_t *)(uintptr_t)0xfe10001c=0x5a000020;
#else
    *(volatile uint32_t *)(uintptr_t)0xfe10001c=0x5a000000|
        (*(volatile uint32_t *)(uintptr_t)0xfe10001c&0x00ffffcf);
    *(volatile uint32_t *)(uintptr_t)0xfe100024=0x5a000000;
#endif
    q9_pi_video_init();
#if Q9A_PI_DEBUG
    if (Q9_BOOT_DEBUG) put("Q9 Pi 400 boot loader\r\n");
#endif
#endif
#if defined(Q9A_SD_BOOT) || defined(Q9A_RAW_BOOT)
#if Q9_BOOT_TIMING && defined(Q9A_SD_BOOT)
    uint64_t ready=q9k64_counter();
#else
    boot_mark(put,"loader ready",q9k64_counter_frequency(firmware_tree));
#endif
    struct q9a_boot_info handoff;
#ifdef Q9A_SD_BOOT
    const char *error=q9_boot_sd(&handoff,(void *)Q9A_BOOT_FILE_ADDRESS,Q9A_BOOT_FILE_LIMIT);
    if(error) {
        put("Q9 boot: ");put(error);put("\r\n");
        for(;;) __asm__ volatile("wfe");
    }
#else
    extern const uint8_t q9boot_file[], q9boot_file_end[];
    size_t length=(size_t)(q9boot_file_end-q9boot_file);
    if(length<Q9A_BOOT_ENTRY_OFFSET+4 || length>Q9A_BOOT_FILE_LIMIT) {
        put("Q9 boot: q9boot exceeds staging limits\r\n");
        for(;;) __asm__ volatile("wfe");
    }
    handoff=(struct q9a_boot_info){Q9A_BOOT_FILE_MAGIC,length,
        (const void *)Q9A_BOOT_FILE_ADDRESS,early_put};
#endif
#if Q9_BOOT_TIMING && defined(Q9A_SD_BOOT)
    uint64_t loaded=q9k64_counter();
#else
    boot_mark(put,"bootfile ready",q9k64_counter_frequency(firmware_tree));
#endif
    const uint8_t *source=(const void *)handoff.modules;
    uint8_t *destination=(void *)(uintptr_t)KERNEL_ADDRESS;
    /* Copy the selected stream without modifying it. Kernel entry clears its own BSS; the
     * untouched staging copy remains available for kernel module validation. */
    for(size_t i=0;i<handoff.count;i++) destination[i]=source[i];
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    size_t line_size=(size_t)4<<((ctr>>16)&15);
    for(uintptr_t p=KERNEL_ADDRESS;p<KERNEL_ADDRESS+handoff.count;p+=line_size)
        __asm__ volatile("dc cvau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish; ic iallu; dsb ish; isb" : : : "memory");
    const void *tree=firmware_tree;
    if(q9_boot_environment(&environment,tree,&handoff)) {
        put("Q9 boot: invalid usable memory map\r\n");for(;;) __asm__ volatile("wfe");
    }
#if Q9_BOOT_TIMING && defined(Q9A_SD_BOOT)
    uint64_t done=q9k64_counter(), hz=q9k64_counter_frequency(firmware_tree);
    extern void q9_sd_timing(void (*)(const char *), uint64_t);
    boot_stamp(video_text,"entry",hz,entry);
    boot_stamp(video_text,"video",hz,ready);
    q9_sd_timing(video_text,hz);
    boot_stamp(video_text,"bootfile ready",hz,loaded);
    boot_stamp(video_text,"handoff ready",hz,done);
#else
    boot_mark(put,"handoff",q9k64_counter_frequency(firmware_tree));
#endif
    ((void (*)(const struct q9a_boot_info *,const struct q9a_boot_environment *))(uintptr_t)
        (KERNEL_ADDRESS+Q9A_BOOT_ENTRY_OFFSET))(&handoff,&environment);
#else
    const uint8_t *m = q9boot_kernel;
    size_t available = (size_t)(q9boot_kernel_end - m);
    if (!q9a_module_integrity(m, available) || (q9boot_kernel_profile[0] != Q9A_ABI_REV || q9boot_kernel_profile[1] != 0)) fail();
    uint32_t size = q9a_read32(m + 4), entry = q9a_read32(m + 0x24), name = q9a_read32(m + 0xc);
    uint32_t bss = q9a_read32(m + 0x2c), stack = q9a_read32(m + 0x30);
    uint64_t address = KERNEL_ADDRESS;
    if (size != available || address != KERNEL_ADDRESS || size > 0x100000 ||
        entry < 0x58 || entry >= size - 4 || (entry & 3) ||
        name < 0x58 || name >= size - 4 || bss > 0x800000 || stack != 0x10000 ||
        size + (uint64_t)bss + stack > RAM_END - address ||
        m[0x12] != 1 || m[0x13] != 12 || !(m[0x15] & 0x20) ||
        q9a_read32(m + 0x34) || q9a_read32(m + 0x38)) fail();
    const char expected[] = "kernel";
    if (sizeof(expected) > size - 4 - name) fail();
    for (unsigned int i = 0; i < sizeof(expected); i++) if (m[name + i] != expected[i]) fail();
    uint8_t *destination = (void *)(uintptr_t)address;
    for (size_t i = 0; i < size; i++) destination[i] = m[i];
    for (size_t i = size; i < size + (size_t)bss + stack; i++) destination[i] = 0;
    /* Publish copied instructions before branching to the module entry. */
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    size_t line_size = (size_t)4 << ((ctr >> 16) & 15);
    for (uintptr_t p = address; p < address + size; p += line_size)
        __asm__ volatile("dc cvau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish; ic iallu; dsb ish; isb" : : : "memory");
    struct q9a_boot_info handoff=q9a_boot_info;
    handoff.early_put=early_put;
    const void *tree=firmware_tree;
    if(q9_boot_environment(&environment,tree,&handoff)) fail();
    ((void (*)(const struct q9a_boot_info *,const struct q9a_boot_environment *))(uintptr_t)
        (address+entry))(&handoff,&environment);
    fail();
#endif
#if defined(Q9A_SD_BOOT) || defined(Q9A_RAW_BOOT)
    for(;;) __asm__ volatile("wfe");
#endif
}
