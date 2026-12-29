/* QEMU Multiboot adapter for the shared native Q9 cold-start test. */
#include "../../core/boot_output.h"
#include "boot_info.h"
#include "e820.h"
#include "pc_clock.h"
#include "pc_video.h"
#include "handoff.h"
#include "q9k64_arch.h"
#include "q9k_arena.h"
#include "q9k_string.h"

extern unsigned char __loader[], __loader_end[], __stack_top[];
extern void q9a_main(const struct q9a_boot_info *,const struct q9a_boot_environment *);
static struct q9a_boot_environment env;
static struct q9a_boot_info info;
static struct bios_range raw[256];
static struct mb_range map[Q9_BOOT_MEMORY_MAX];

static void console(unsigned char c)
{
    while (!(inb(0x3fd)&32)) {}
    outb(0x3f8,c);
}
static void print(const char *s) { while (*s) console(*s++); }
static void decimal(uint64_t v)
{
    if (v>=10) decimal(v/10);
    console('0'+v%10);
}

void q9k64_test_finish(unsigned result)
{
#ifdef CONTEXT_TEST
    static int started;
    extern void test_context(void);
    if(!result && !started++) test_context();
#endif
    outb(0xf4,result);
    for (;;) __asm__ volatile("hlt");
}
int q9k64_cpu_initialize(void)
{
    uint32_t lo,hi;
    __asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(0xc0000080U));
    return (lo & (1U<<10)) != 0;
}
uint64_t q9k64_counter(void) { return pc_cycles(); }
uint64_t q9k64_counter_frequency(const void *context)
{
    (void)context;
    uint64_t epoch;
    uint32_t rate;
    return pc_calibrate(&epoch,&rate) ? 0 : (uint64_t)rate*1000;
}

/* Exercise both ends of the highest page before the full arena takes it. */
static int probe(uintptr_t top)
{
    Q9X_Arena arena;
    Q9X_ArenaInit(&arena);
    size_t n=4096;
    void *block;
    if (Q9X_ArenaAddRegion(&arena,(void *)(top-n),n) ||
        Q9X_ArenaAlloc(&arena,&n,&block) || (uintptr_t)block!=top-4096) return 0;
    volatile uint64_t *p=block;
    p[0]=top;
    p[511]=~top;
    return p[0]==top && p[511]==~top && !Q9X_ArenaFree(&arena,block,n);
}

#ifndef Q9A_TEST
extern uint64_t dirs[];
/* This port enters on one CPU with an identity map and no firmware page
 * tables. Map only complete large pages inside the verified GOP aperture. */
static void framebuffer_write_combine(const struct pc_video *video)
{
    const uint64_t page = 0x200000;
    uint64_t first = (video->base + page - 1) / page;
    uint64_t end = (video->base + (uint64_t)video->pitch * video->height) / page;
    uint32_t eax, ebx, ecx, edx;
    __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "0"(1));
    if (!(edx & (1U << 16)) || first >= end) return;

    /* All normal mappings select PAT slot zero. Use slot one (PWT) for
     * framebuffer stores while retaining the firmware's other entries. */
    __asm__ volatile("rdmsr" : "=a"(eax), "=d"(edx) : "c"(0x277U));
    eax = (eax & ~(255U << 8)) | (1U << 8);
    __asm__ volatile("wbinvd; wrmsr" :: "a"(eax), "d"(edx), "c"(0x277U) : "memory");
    for (uint64_t i = first; i < end; ++i) dirs[i] |= 8;
    __asm__ volatile("mov %%cr3,%%rax; mov %%rax,%%cr3" ::: "rax", "memory");
}
static void activate(void)
{
    /* After unpacking, protect the immutable module pool from user writes. */
    dirs[1]=(dirs[1]|4ULL)&~2ULL;
    __asm__ volatile("mov %%cr3,%%rax; mov %%rax,%%cr3":::"rax","memory");
}
#endif

void pc_boot(const uint32_t *mb)
{
    outb(0x3fb,0x80);outb(0x3f8,1);outb(0x3f9,0);outb(0x3fb,3);
    if (Q9_BOOT_DEBUG) print("Q9 x86-64: long mode\r\n");
    const struct pc_video *video = PC_VIDEO;
    if (mb[0] & PC_EFI_DISK_FLAG)
        video = (const void *)((const uint8_t *)mb + PC_EFI_VIDEO_SLOT);
    if (video->magic == PC_VIDEO_MAGIC && pc_video_valid(video))
        *PC_X64_VIDEO = *video;
    else
        PC_X64_VIDEO->magic = 0;
    if (!(mb[0]&(1U<<6))) goto fail;
    uintptr_t pos=mb[12], end=pos+mb[11];
    if (!pos || end>UINT64_C(0x100000000)) goto fail;
    unsigned count=0;
    while (pos<end) {
        if (end-pos<sizeof(struct mb_range) || count>=256) goto fail;
        const struct mb_range *r=(const void *)pos;
        if (r->size<20 || r->size>end-pos-4) goto fail;
        raw[count++]=(struct bios_range){r->base,r->length,r->type,1};
        pos+=4UL+r->size;
    }
    unsigned ranges=q9_pc_ram_map(raw,count,map)/sizeof(*map);
    env.magic=Q9A_BOOT_ENV_MAGIC;
    env.abi=Q9A_BOOT_ENV_ABI;
    env.size=sizeof env;
    env.loader_start=(uintptr_t)__loader;
    env.loader_end=(uintptr_t)__loader_end;
    env.module_start=0x200000;
    env.module_size=0x100000;
    uintptr_t floor=(uintptr_t)__stack_top;
#ifndef Q9A_TEST
    if(!(mb[0]&8) || mb[5]!=1) goto fail;
    const uint32_t *bundle=(const void *)(uintptr_t)mb[6];
    if(bundle[0]<floor || bundle[1]<=bundle[0]) goto fail;
    env.stream_start=bundle[0];
    env.stream_size=bundle[1]-bundle[0];
    env.activate_memory=activate;
    info.magic=Q9A_BOOT_FILE_MAGIC;
    info.modules=(const void *)env.stream_start;
    info.count=env.stream_size;
    floor=bundle[1];
#else
    info.magic=Q9A_BOOT_MAGIC;
#endif
    q9_boot_memory_init(&env.memory);
    uint64_t top=0,total=0;
    for(unsigned i=0;i<ranges;i++) {
        uint64_t a=map[i].base,b=(a+map[i].length)&~4095ULL;
        if(a<floor) a=floor;
#ifndef Q9A_TEST
        a=(a+0x1fffff)&~0x1fffffULL;
        b&=~0x1fffffULL;
        for(uint64_t j=a>>21;j<(b>>21);j++) dirs[j]|=4;
#endif
        a=(a+4095)&~4095ULL;
        if(a>=b) continue;
        uint64_t len=b-a;
        if(!q9_boot_memory_add(&env.memory,a>>32,(uint32_t)a,len>>32,(uint32_t)len,
                               Q9_BOOT_RAM_BYTE,Q9_BOOT_RAM_FREE)) goto fail;
        top=b;total+=len;
    }
    if(!top || !probe(top)) goto fail;
    if (Q9_BOOT_DEBUG) {
        print("Arena MiB: ");decimal(total>>20);
        print("  Tested page MiB: ");decimal((top-4096)>>20);print("\r\n");
    }
#ifndef Q9A_TEST
    if ((mb[0] & PC_EFI_DISK_FLAG) && PC_X64_VIDEO->magic == PC_VIDEO_MAGIC &&
        PC_X64_VIDEO->width == 3840)
        framebuffer_write_combine(PC_X64_VIDEO);
#endif
    info.early_put=console;
    q9a_main(&info,&env);
fail:
    print("Q9 x86-64: handoff failed\r\n");
    q9k64_test_finish(1);
}
