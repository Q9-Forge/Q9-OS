/* Read files into page-aligned storage, returning unused alignment slack now. */
#ifndef Q9A_MODULE_STORAGE_H
#define Q9A_MODULE_STORAGE_H
static uint32_t module_file_allocate(size_t *size,void **data)
{
    size_t used=(*size+Q9X_ARENA_GRANULE-1)&~(size_t)(Q9X_ARENA_GRANULE-1);
    size_t reserved=used+4095;
    void *block=0;
    uint32_t error=module_alloc(&reserved,&block);
    /* Preserve the old path when fragmentation leaves no alignment headroom. */
    if(error==Q9_ERR_MEMFUL) { *size=used;return module_alloc(size,data); }
    if(error) return error;
    uintptr_t base=(uintptr_t)block,aligned=(base+4095)&~(uintptr_t)4095;
    size_t prefix=aligned-base,suffix=reserved-prefix-used;
    if(prefix) system_release(block,prefix);
    if(suffix) system_release((void *)(aligned+used),suffix);
    *data=(void *)aligned;*size=used;return 0;
}
#endif
