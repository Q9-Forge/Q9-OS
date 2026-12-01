/* Private memory allocation and return. Case fragment included inside q9a_exception's switch. */
    case Q9A_SRQMEM: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PARAM; f->x[1]=0;
        if (!a || a>UINT32_MAX || b>UINT16_MAX) break;
        if (b) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_NORAM; break; }
        struct user_block *slot=0;
        for (unsigned int i=0;i<Q9A_MAX_MEMORY_BLOCKS;i++)
            if (!current->blocks[i].address) { slot=&current->blocks[i]; break; }
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MEMFUL;
        if (!slot) break;
        size_t size=a==UINT32_MAX?Q9X_ArenaLargestFree(arena):(size_t)a;
        if(!size && reclaim_modules()) size=Q9X_ArenaLargestFree(arena);
        if(!size) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MEMFUL; break; }
        void *address=0;
        uint32_t error=module_alloc(&size,&address);
        if (error) { f->x[0]=(uint64_t)(int64_t)-(int)error; break; }
        memset(address,0,size);
        *slot=(struct user_block){address,size};
        f->x[0]=(uintptr_t)address; f->x[1]=size; break;
    }
    case Q9A_SRTMEM: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_BPADDR;
        if (b>UINT32_MAX) break;
        if (!b) { f->x[0]=0; break; }
        size_t size=((size_t)b+Q9X_ARENA_GRANULE-1)&~(size_t)(Q9X_ARENA_GRANULE-1);
        for (unsigned int i=0;i<Q9A_MAX_MEMORY_BLOCKS;i++) {
            struct user_block *block=&current->blocks[i];
            if ((uintptr_t)block->address!=a || block->size!=size) continue;
            uint32_t error=Q9X_ArenaFree(arena,block->address,block->size);
            if (!error) { cancel_block_reads(current,block); *block=(struct user_block){0}; }
            f->x[0]=(uint64_t)(int64_t)-(int)error; break;
        }
        break;
    }
