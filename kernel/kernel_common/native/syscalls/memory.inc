/* Native register bindings for the common process memory services. */
    case Q9A_SRQMEM: {
        f->x[0]=(uint64_t)-(int64_t)Q9_ERR_PARAM;
        f->x[1]=0;
        if (!a || a>UINT32_MAX || b>UINT16_MAX) break;
        if (b) { f->x[0]=(uint64_t)-(int64_t)Q9_ERR_NORAM; break; }
        Q9_Memory memory={arena,current->blocks,Q9A_MAX_MEMORY_BLOCKS,reclaim_modules};
        Q9_MemoryBlock grant;
        uint32_t error=q9_request_memory(memory,(size_t)a,a==UINT32_MAX,1,&grant);
        if (error) { f->x[0]=(uint64_t)-(int64_t)error; break; }
        f->x[0]=(uintptr_t)grant.address;
        f->x[1]=grant.size;
        break;
    }
    case Q9A_SRTMEM: {
        f->x[0]=(uint64_t)-(int64_t)Q9_ERR_BPADDR;
        if (b>UINT32_MAX) break;
        Q9_Memory memory={arena,current->blocks,Q9A_MAX_MEMORY_BLOCKS,0};
        Q9_MemoryBlock released;
        uint32_t error=q9_return_memory(memory,(void *)a,(size_t)b,&released);
        if (!error && b) cancel_block_reads(current,&released);
        f->x[0]=(uint64_t)-(int64_t)error;
        break;
    }
