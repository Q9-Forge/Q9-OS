/* Q9 ARM64 cold start, UART and allocator bring-up; then enter the process runtime. */
#include <stdint.h>
#include "boot_info.h"
#include "boot_modules.h"
#include "q9x86_arena.h"
#include "q9x86_errno.h"
#include "q9x86_string.h"
#include "../kernel_common/boot_arena.h"

#define CPACR_FPEN_NO_TRAP (UINT64_C(3) << 20)
static const struct q9a_boot_environment *environment;
static struct q9a_platform_ops platform_ops;
const struct q9a_boot_environment *q9a_environment(void) { return environment; }
void q9a_platform_set(const struct q9a_platform_ops *ops) { platform_ops=*ops; }
void q9a_idle(void) { platform_ops.idle(); }
int q9a_firmware_call(volatile uint32_t *message)
{ return platform_ops.firmware_call?platform_ops.firmware_call(message):0; }

static void (*early_console)(unsigned char);
static void (*runtime_console)(void *,unsigned char);
static void *console_context;
static const void *platform_boot_context;
void q9a_early_putchar(unsigned char ch) { if(early_console) early_console(ch); }
const void *q9a_boot_context(void) { return platform_boot_context; }
void q9a_set_console(void (*put)(void *,unsigned char),void *context)
{ console_context=context;runtime_console=put; }
void q9a_putchar(unsigned char ch)
{ if(runtime_console) runtime_console(console_context,ch);else q9a_early_putchar(ch); }
void q9a_puts(const char *text) { while(*text) q9a_putchar((unsigned char)*text++); }

#ifdef Q9A_TEST
static void finish(unsigned int result)
{
    /* AArch64 semihosting SYS_EXIT_EXTENDED, enabled explicitly by the runner. */
    uint64_t block[2] = {0x20026, result};
    register uint64_t operation __asm__("x0") = 0x20;
    register uint64_t argument __asm__("x1") = (uintptr_t)block;
    __asm__ volatile("hlt #0xf000" : "+r"(operation), "+r"(argument) : : "memory");
    for (;;) __asm__ volatile("wfe");
}

#endif

void q9a_power(uint64_t operation) { if(platform_ops.power) platform_ops.power(operation); }
extern void q9a_start_runtime(Q9X_Arena *, uint64_t, uint64_t, const struct q9a_boot_info *);

static int boot_read(void *context,void *out,size_t size)
{
    const uint8_t **source=context;
    memcpy(out,*source,size);*source+=size;return 0;
}
static const struct q9a_boot_info *prepare_boot(const struct q9a_boot_info *input)
{
    uintptr_t p=(uintptr_t)input;
    if(p<environment->loader_start || p>environment->loader_end-sizeof(*input)) return 0;
    if(input->magic!=Q9A_BOOT_FILE_MAGIC) return input->magic==Q9A_BOOT_MAGIC?input:0;
    if((uintptr_t)input->modules!=environment->stream_start ||
       input->count!=environment->stream_size || input->count>Q9A_BOOT_FILE_LIMIT || input->count<Q9A_BOOT_ENTRY_OFFSET+4) return 0;
    struct q9a_boot_info *output=(void *)(uintptr_t)environment->module_start;
    struct q9a_boot_module *modules=(void *)(uintptr_t)(environment->module_start+0x40);
    const uint8_t *source=(const void *)input->modules,*kernel;
    size_t size;
    if(q9_boot_bundle(boot_read,&source,input->count,(void *)(uintptr_t)(environment->module_start+0x1000),environment->module_size-0x1000,
                      modules,output,&kernel,&size)) return 0;
    extern const uint8_t q9a_kernel_module[],__bss_start[];
    /* The raw stream must begin with this exact kernel image. All format,
     * profile, type and directory checks remain in the kernel runtime. */
    if(size!=(size_t)(__bss_start-q9a_kernel_module) ||
       q9a_read32(kernel+0x24)!=Q9A_BOOT_ENTRY_OFFSET ||
       memcmp(kernel,q9a_kernel_module,size)) return 0;
    output->early_put=input->early_put;
    return output;
}
void q9a_main(const struct q9a_boot_info *boot_info, const struct q9a_boot_environment *env)
{
    if(!env || env->magic!=Q9A_BOOT_ENV_MAGIC || env->abi!=Q9A_BOOT_ENV_ABI ||
       env->size!=sizeof(*env) || !q9_boot_memory_valid(&env->memory,UINT32_MAX,UINT32_MAX,4096) || !q9a_memory_count(env) || q9a_memory_count(env)>Q9A_BOOT_MEMORY_RANGES ||
       env->loader_start>=env->loader_end || env->loader_end-env->loader_start<sizeof(*boot_info) ||
       (env->stream_size && env->module_size<0x2000) || env->module_size>0x100000 || (env->module_start&4095) ||
       env->module_start>UINTPTR_MAX-env->module_size ||
       env->stream_start>UINTPTR_MAX-env->stream_size) goto fail;
    extern const uint8_t q9a_kernel_module[],__stack_top[];
    uintptr_t kernel_start=(uintptr_t)q9a_kernel_module,kernel_end=(uintptr_t)__stack_top;
    if(env->module_start<env->loader_end || env->module_start+env->module_size>kernel_start ||
       (env->stream_size && env->stream_start<kernel_end && env->stream_start+env->stream_size>env->loader_start)) goto fail;
    environment=env;
    if((uintptr_t)boot_info>=env->loader_start && (uintptr_t)boot_info<=env->loader_end-sizeof(*boot_info))
        early_console=boot_info->early_put;
    boot_info=prepare_boot(boot_info);
    if(!boot_info) {
        q9a_puts("Q9 kernel: invalid boot module stream\r\n");goto fail;
    }
    if(env->activate_memory) {
        uintptr_t entry=(uintptr_t)env->activate_memory;
        if(entry<env->loader_start || entry>=env->loader_end) goto fail;
        env->activate_memory();
    }
    platform_boot_context=env->firmware_context;
    static Q9X_Arena arena;
    void *first = 0, *second = 0;
    size_t a = 1, b = 4097;
    uint64_t level, start, now, frequency, cpacr;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(level));
    if (level != 4 || sizeof(void *) != 8) goto fail;
    /* Let EL0 programs use FP/SIMD (double, float); context.S keeps that state per process. */
    __asm__ volatile("mrs %0, cpacr_el1" : "=r"(cpacr));
    cpacr |= CPACR_FPEN_NO_TRAP;
    __asm__ volatile("msr cpacr_el1, %0; isb" : : "r"(cpacr) : "memory");
    Q9X_ArenaInit(&arena);
    uint64_t previous=0;
    for(uint64_t i=0;i<q9a_memory_count(env);i++) {
        const unsigned char *record=env->memory.bytes+16+i*24;
        if(!(q9_boot_u32(record+16)&Q9_BOOT_RAM_BYTE) || q9_boot_u32(record+20)!=Q9_BOOT_RAM_FREE)continue;
        uint64_t start=q9a_memory_start(env,i),end=q9a_memory_end(env,i);
        if((start&4095) || (end&4095) || start>=end || start<previous ||
           (start<env->loader_end && end>env->loader_start) ||
           (start<env->module_start+env->module_size && end>env->module_start) ||
           (start<kernel_end && end>kernel_start) ||
           (env->stream_size && start<env->stream_start+env->stream_size && end>env->stream_start)) goto fail;
        previous=end;
    }
    if(q9_boot_arena_import(&arena,&env->memory,4096)!=Q9_ERR_OK) goto fail;
    size_t total=arena.free_size;
    if (Q9X_ArenaAlloc(&arena, &a, &first) != Q9_ERR_OK || a != 16) goto fail;
    if (Q9X_ArenaAlloc(&arena, &b, &second) != Q9_ERR_OK || b != 4112) goto fail;
    if (first == second || ((uintptr_t)first & 15) || ((uintptr_t)second & 15)) goto fail;
    *(volatile uint64_t *)first = UINT64_C(0x123456789abcdef0);
    *(volatile uint64_t *)second = UINT64_C(0xfedcba9876543210);
    if (*(volatile uint64_t *)first != UINT64_C(0x123456789abcdef0)) goto fail;
    if (Q9X_ArenaFree(&arena, first, a) != Q9_ERR_OK) goto fail;
    if (Q9X_ArenaFree(&arena, second, b) != Q9_ERR_OK) goto fail;
    if (arena.free_size != total) goto fail;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frequency));
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(start));
    if (frequency == 0) goto fail;
    do { __asm__ volatile("mrs %0, cntpct_el0" : "=r"(now)); } while (now == start);
#ifdef Q9A_TEST
    q9a_puts("Q9 ARM64: BOOTSTRAP PASS\r\n");
    finish(0);
#else
    q9a_start_runtime(&arena, start, frequency, boot_info);
#endif
fail:
    q9a_puts("Q9 ARM64: BOOTSTRAP FAIL\r\n");
#ifdef Q9A_TEST
    finish(1);
#else
    for (;;) __asm__ volatile("wfe");
#endif
}
