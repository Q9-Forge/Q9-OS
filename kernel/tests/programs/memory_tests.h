/* Native user allocation ownership/lifetime checks, driven by QEMU suites. */
struct heap_payload { char mode[16]; uint64_t address, size; };
static uint64_t process_memory(uint32_t pid)
{
    struct q9a_process p;
    for (unsigned int i=0;!call(Q9A_PROCESS,i,(uintptr_t)&p).value;i++) if (p.pid==pid) return p.memory;
    return UINT64_MAX;
}
static volatile uintptr_t heap_read_buffer, heap_reused_buffer;
static volatile uint32_t heap_cancel_error;
static void heap_cancel_handler(uint32_t code, uint32_t pending)
{
    (void)pending;
    if (code!=777 || return_memory((void *)heap_read_buffer,32).value) { heap_cancel_error=1; return; }
    struct result reused=request_memory(32,0);
    if (reused.value<=0) { heap_cancel_error=2; return; }
    heap_reused_buffer=(uintptr_t)reused.value;
    for (unsigned int i=0;i<32;i++) ((volatile unsigned char *)heap_reused_buffer)[i]=0x5a;
}
static int memory_child(const char *args, const struct q9a_fork_params *startup)
{
    if (equal(args,"heap-sender")) {
        call(Q9A_SLEEP,51,0);
        return call(Q9A_SEND,sig_parent(startup->proc_id),777).value?201:0;
    }
    const struct heap_payload *payload=(const void *)args;
    if (startup->param_size!=sizeof(*payload)) return 202;
    if (equal(args,"heap-foreign")) {
        if (return_memory((void *)(uintptr_t)payload->address,(uint32_t)payload->size).value!=-210 ||
            call3(Q9A_I_WRITE,1,payload->address,1).value!=-225 ||
            call(Q9A_MEMORY,payload->address,0).value!=-1) return 203;
        struct result leaked=request_memory(1234,0);
        return leaked.value>0?0:204; /* Exit must reclaim it; no inheritance. */
    }
    if (equal(args,"heap-after")) {
        if (return_memory((void *)(uintptr_t)payload->address,(uint32_t)payload->size).value!=-210 ||
            process_memory(startup->proc_id)!=startup->mem_size) return 205;
        return 0;
    }
    if (equal(args,"heap-chain")) {
        struct result block=request_memory(4096,0);
        if (block.value<=0) return 206;
        struct heap_payload *next=(void *)(uintptr_t)block.value;
        const char *mode="heap-after";
        for (unsigned int i=0;i<sizeof(*next);i++) ((volatile unsigned char *)next)[i]=0;
        for (unsigned int i=0;mode[i];i++) ((volatile char *)next->mode)[i]=mode[i];
        next->address=(uintptr_t)block.value; next->size=block.extra;
        struct q9a_fork_request *request=(void *)((uintptr_t)block.value+128);
        for (unsigned int i=0;i<sizeof(*request);i++) ((volatile unsigned char *)request)[i]=0;
        request->mod_name=(uintptr_t)"probe"; request->params=(uintptr_t)next;
        request->param_size=sizeof(*next); request->path_count=3;
        chain_program(request); /* Both request and parameters occupy memory chain frees. */
    }
    return 207;
}
static int memory_console_test(const struct q9a_fork_params *startup)
{
    (void)startup;
    struct result block=request_memory(32,0);
    if (block.value<=0) return 208;
    heap_read_buffer=(uintptr_t)block.value;
    if (intercept(heap_cancel_handler).value) return 209;
    struct result child=fork_program_paths("probe","heap-sender",3);
    if (child.value<=0) return 210;
    put("heap console ready\r\n");
    struct result read=call3(Q9A_I_READLN,0,heap_read_buffer,32);
    if (read.value!=-210 || heap_cancel_error || !heap_reused_buffer) return 211;
    put("heap read canceled; enter fresh line\r\n");
    char fresh[16];
    read=call3(Q9A_I_READLN,0,(uintptr_t)fresh,sizeof(fresh));
    if (read.value!=6 || fresh[0]!='f' || fresh[4]!='h' || fresh[5]!='\r') return 212;
    for (unsigned int i=0;i<32;i++) if (((volatile unsigned char *)heap_reused_buffer)[i]!=0x5a) return 213;
    if (!process_reap(child.value,0) || return_memory((void *)heap_reused_buffer,32).value || intercept(0).value) return 214;
    put("heap console PASS\r\n"); return 0;
}
static int memory_test(const struct q9a_fork_params *startup)
{
    struct q9a_memory before,after;
    if (call(Q9A_MEMORY,(uintptr_t)&before,0).value) return 215;
    uint64_t initial=process_memory(startup->proc_id);
    if (request_memory(0,0).value!=-225 || call(Q9A_SRQMEM,UINT64_MAX,0).value!=-225 ||
        call(Q9A_SRQMEM,1,65536).value!=-225 || request_memory(1,1).value!=-237 ||
        request_memory(0xfffffff0U,0).value!=-207 || return_memory(0,0).value ||
        call(Q9A_SRTMEM,0,UINT64_MAX).value!=-210) return 216;
    const unsigned int sizes[]={1,15,16,17}, actual[]={16,16,16,32};
    struct result blocks[4];
    for (unsigned int i=0;i<4;i++) {
        blocks[i]=request_memory(sizes[i],0);
        if (blocks[i].value<=0 || ((uint64_t)blocks[i].value&15) || blocks[i].extra!=actual[i]) return 217;
        for (unsigned int j=0;j<actual[i];j++) if (((volatile unsigned char *)(uintptr_t)blocks[i].value)[j]) return 218;
    }
    if (process_memory(startup->proc_id)!=initial+80 ||
        return_memory((void *)(uintptr_t)blocks[3].value,16).value!=-210 ||
        return_memory((void *)((uintptr_t)blocks[3].value+16),16).value!=-210 ||
        return_memory((void *)startup,16).value!=-210 ||
        return_memory((void *)(uintptr_t)blocks[3].value,0).value) return 219;
    /* Syscalls can use allocated blocks as writable records and read buffers. */
    if (call(Q9A_ID,(uint64_t)blocks[0].value,0).value ||
        ((struct q9a_identity *)(uintptr_t)blocks[0].value)->pid!=startup->proc_id ||
        call3(Q9A_I_WRITE,1,(uint64_t)blocks[0].value+15,2).value!=-225) return 220;
    struct result file=call(Q9A_I_CREATE,(uintptr_t)"/dd/heap-io",3);
    if (file.value<0) return 230;
    for (unsigned int i=0;i<32;i++) ((volatile unsigned char *)(uintptr_t)blocks[3].value)[i]=(unsigned char)(0x40+i);
    if (call3(Q9A_I_WRITE,(uint64_t)file.value,(uint64_t)blocks[3].value,32).value!=32 ||
        call(Q9A_I_SEEK,(uint64_t)file.value,0).value ||
        call3(Q9A_I_READ,(uint64_t)file.value,(uint64_t)blocks[1].value,16).value!=16) return 231;
    for (unsigned int i=0;i<16;i++) if (((volatile unsigned char *)(uintptr_t)blocks[1].value)[i]!=(unsigned char)(0x40+i)) return 232;
    if (call(Q9A_I_CLOSE,(uint64_t)file.value,0).value || call(Q9A_I_DELETE,(uintptr_t)"/dd/heap-io",0).value) return 233;
    struct heap_payload payload={.mode="heap-foreign",.address=(uint64_t)blocks[0].value,.size=16};
    struct q9a_fork_request child={.mod_name=(uintptr_t)"probe",.params=(uintptr_t)&payload,
        .param_size=sizeof(payload),.path_count=3};
    if (!process_reap(call(Q9A_FORK,(uintptr_t)&child,0).value,0)) return 221;
    for (unsigned int i=0;i<4;i++) {
        if (return_memory((void *)(uintptr_t)blocks[i].value,sizes[i]).value ||
            return_memory((void *)(uintptr_t)blocks[i].value,sizes[i]).value!=-210 ||
            call(Q9A_ID,(uint64_t)blocks[i].value,0).value!=-210) return 222;
    }
    struct q9a_memory largest_before;
    if (call(Q9A_MEMORY,(uintptr_t)&largest_before,0).value) return 223;
    struct result largest=request_memory(UINT32_MAX,0);
    if (largest.value<=0 || largest.extra!=largest_before.largest ||
        return_memory((void *)(uintptr_t)largest.value,(uint32_t)largest.extra).value) return 224;
    struct result slots[Q9A_MAX_MEMORY_BLOCKS];
    for (unsigned int i=0;i<Q9A_MAX_MEMORY_BLOCKS;i++) {
        slots[i]=request_memory(1,0); if (slots[i].value<=0) return 225;
    }
    if (request_memory(1,0).value!=-207) return 226;
    for (unsigned int i=0;i<Q9A_MAX_MEMORY_BLOCKS;i++) if (return_memory((void *)(uintptr_t)slots[i].value,1).value) return 227;
    payload=(struct heap_payload){.mode="heap-chain"};
    for (unsigned int i=0;i<3;i++) if (!process_reap(call(Q9A_FORK,(uintptr_t)&child,0).value,0)) return 228;
    if (call(Q9A_MEMORY,(uintptr_t)&after,0).value || before.free!=after.free ||
        process_memory(startup->proc_id)!=initial) return 229;
    put("user memory PASS\r\n"); return 0;
}
