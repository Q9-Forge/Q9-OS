/* Normalize firmware information before entering the board-independent kernel. */
#include "../boot_info.h"
#include "../platform.h"
#include "../pi400/native/memory.h"
#ifdef Q9A_BOARD_PI400
extern int q9_pi_memory_reservations(struct q9_memory_map *);
#endif
#ifdef Q9A_IDENTITY_MMU
/* Usable ranges must consist of whole identity-mapped blocks. */
#define RANGE_ALIGNMENT ((uint64_t)Q9A_IDENTITY_BLOCK_SIZE)
extern void q9a_enable_identity_mmu(const struct q9a_boot_environment *);
static const struct q9a_boot_environment *mapped_environment;
static void activate_memory(void) { q9a_enable_identity_mmu(mapped_environment); }
#else
#define RANGE_ALIGNMENT UINT64_C(4096)
#endif
int q9_boot_environment(struct q9a_boot_environment *env,const void *tree,
                        const struct q9a_boot_info *info)
{
    *env=(struct q9a_boot_environment){.magic=Q9A_BOOT_ENV_MAGIC,.abi=Q9A_BOOT_ENV_ABI,
        .size=sizeof(*env),.loader_start=Q9A_BOOT_ADDRESS,.loader_end=Q9A_BOOT_POOL_ADDRESS,
        .module_start=Q9A_BOOT_POOL_ADDRESS,.module_size=Q9A_BOOT_POOL_SIZE,.firmware_context=tree};
#ifdef Q9A_IDENTITY_MMU
    mapped_environment=env;
    env->activate_memory=activate_memory;
#endif
    if(info->magic==Q9A_BOOT_FILE_MAGIC) {
        env->stream_start=(uintptr_t)info->modules;env->stream_size=info->count;
    } else {
        env->loader_end=Q9A_KERNEL_ADDRESS;
        env->module_start=Q9A_KERNEL_ADDRESS;env->module_size=0;
    }
    /* Both boards keep the loader, kernel, stacks and raw stream in the first 16 MiB. */
    struct q9_memory_map map;
#ifdef Q9A_BOARD_PI400
    if(!q9_memory_parse(tree,256*1024,&map) || !q9_memory_exclude(&map,0,Q9A_RESERVED_END) ||
       !q9_memory_exclude(&map,0xfc000000,UINT64_MAX-0xfc000000) || !q9_pi_memory_reservations(&map)) return -1;
#else
    /* QEMU's device tree describes the RAM selected with -m. Without a valid
     * tree the loader keeps the 128-MiB profile. */
    if(!q9_memory_parse(tree,Q9A_FIRMWARE_TREE_LIMIT,&map) || !q9_memory_exclude(&map,0,Q9A_RESERVED_END)) {
        map=(struct q9_memory_map){.range={{Q9A_RESERVED_END,Q9A_RAM_END}},.count=1};
        env->firmware_context=0;
    }
    if(!q9_memory_exclude(&map,(uint64_t)Q9A_USABLE_LIMIT,UINT64_MAX-(uint64_t)Q9A_USABLE_LIMIT)) return -1;
#endif
    for(unsigned i=0;i<map.count;i++) {
        uint64_t start=(map.range[i].start+RANGE_ALIGNMENT-1)&~(RANGE_ALIGNMENT-1);
        uint64_t end=map.range[i].end&~(RANGE_ALIGNMENT-1);
        if(start<end) env->memory[env->memory_count++]=(struct q9a_memory_range){start,end};
    }
    for(uint64_t i=1;i<env->memory_count;i++) {
        struct q9a_memory_range value=env->memory[i];uint64_t j=i;
        while(j && env->memory[j-1].start>value.start) { env->memory[j]=env->memory[j-1];j--; }
        env->memory[j]=value;
    }
    return env->memory_count?0:-1;
}
