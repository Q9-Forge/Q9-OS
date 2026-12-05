/* Normalize firmware information before entering the board-independent kernel. */
#include "../boot_info.h"
#include "../platform.h"
#ifdef Q9A_BOARD_PI400
#include "../pi400/native/memory.h"
extern int q9_pi_memory_reservations(struct q9_memory_map *);
#endif
#ifdef Q9A_IDENTITY_MMU
extern void q9a_enable_identity_mmu(void *,size_t);
static void activate_memory(void) { q9a_enable_identity_mmu(0,0); }
#endif
int q9_boot_environment(struct q9a_boot_environment *env,const void *tree,
                        const struct q9a_boot_info *info)
{
    *env=(struct q9a_boot_environment){.magic=Q9A_BOOT_ENV_MAGIC,.abi=Q9A_BOOT_ENV_ABI,
        .size=sizeof(*env),.loader_start=Q9A_BOOT_ADDRESS,.loader_end=Q9A_BOOT_POOL_ADDRESS,
        .module_start=Q9A_BOOT_POOL_ADDRESS,.module_size=0x100000,.firmware_context=tree};
#ifdef Q9A_IDENTITY_MMU
    env->activate_memory=activate_memory;
#endif
    if(info->magic==Q9A_BOOT_FILE_MAGIC) {
        env->stream_start=(uintptr_t)info->modules;env->stream_size=info->count;
    } else {
        env->loader_end=Q9A_KERNEL_ADDRESS;
        env->module_start=Q9A_KERNEL_ADDRESS;env->module_size=0;
    }
#ifdef Q9A_BOARD_PI400
    struct q9_memory_map map;
    if(!q9_memory_parse(tree,256*1024,&map) || !q9_memory_exclude(&map,0,0x1000000) ||
       !q9_memory_exclude(&map,0xfc000000,UINT64_MAX-0xfc000000) || !q9_pi_memory_reservations(&map)) return -1;
    for(unsigned i=0;i<map.count;i++) {
        uint64_t start=(map.range[i].start+4095)&~UINT64_C(4095),end=map.range[i].end&~UINT64_C(4095);
        if(start<end) env->memory[env->memory_count++]=(struct q9a_memory_range){start,end};
    }
#else
    /* QEMU's configured virt RAM; exclude the first 16 MiB for all boot images,
     * kernel state, stacks and the raw stream. FDT discovery is shared with Pi. */
    (void)tree;
    env->memory_count=1;
    env->memory[0]=(struct q9a_memory_range){0x41000000,Q9A_RAM_END};
#endif
    for(uint64_t i=1;i<env->memory_count;i++) {
        struct q9a_memory_range value=env->memory[i];uint64_t j=i;
        while(j && env->memory[j-1].start>value.start) { env->memory[j]=env->memory[j-1];j--; }
        env->memory[j]=value;
    }
    return env->memory_count?0:-1;
}
