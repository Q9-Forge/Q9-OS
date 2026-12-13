/* Guest loader checks driven by module_loading_test.py and real DriveWire. */
#define LARGEST_MODULE  0x200000U   /* largest module file (MAX_MODULE_FILE) */
static int loader_present(const char *name, uint32_t *links, uint64_t *address)
{
    struct q9a_module module;
    for (unsigned int i=0;!call(Q9A_MODULE,i,(uintptr_t)&module).value;i++) if(equal(module.name,name)) {
        if(links) *links=module.links;
        if(address) *address=module.address;
        return 1;
    }
    return 0;
}
static int loader_test(const struct q9a_fork_params *startup)
{
    struct q9a_memory before,after;
    if(call(Q9A_MEMORY,(uintptr_t)&before,0).value) return 160;
    struct result link=call(Q9A_LINK,(uintptr_t)"probe",0x0101);
    if(link.value!=(int64_t)startup->mod_head || !link.extra || *(uint16_t *)(uintptr_t)link.value!=Q9A_MODULE_SYNC ||
        call(Q9A_UNLINK,(uint64_t)link.value,0).value || call(Q9A_UNLINK,(uint64_t)link.value,0).value!=-221) return 161;
    if(call(Q9A_LINK,(uintptr_t)"probe",UINT64_MAX).value!=-225 ||
        call(Q9A_LINK,(uintptr_t)"probe",0x20000).value!=-225 ||
        call(Q9A_LINK,(uintptr_t)"probe",Q9A_LINK_KEEP|0x0102).value!=-221 ||
        call(Q9A_LINK,(uintptr_t)"probe",0x0102).value!=-221 ||
        call(Q9A_LOAD,0,0).value!=-225 || call(Q9A_UNLINK,1,0).value!=-221) return 162;
    const char *bad[]={"bad-crc","bad-parity","old-abi","wrong-arch","truncated","bad-data","valid-then-bad","oversized","duplicate-group","system-code"};
    const int errors[]={232,236,234,234,205,234,232,205,231,234};
    for(unsigned int i=0;i<sizeof(bad)/sizeof(bad[0]);i++) {
        struct result result=call(Q9A_LOAD,(uintptr_t)bad[i],0);
        if(result.value!=-errors[i]) { put("loader bad fixture ");put(bad[i]);put(" error ");number((uint64_t)-result.value);put("\r\n");return 163; }
        if(loader_present("diskhello",0,0) || loader_present("diskother",0,0)) return 164;
        call(Q9A_MEMORY,(uintptr_t)&after,0);
        if(after.free!=before.free) return 165;
    }
    if(call(Q9A_LOAD,(uintptr_t)"diskhello",2).value!=-225) return 166;
    struct result data_load=call(Q9A_LOAD,(uintptr_t)"from-data",1);
    if(data_load.value<=0) return 181;
    struct result output=call(Q9A_I_CREATE,(uintptr_t)"/dd/linked-header",2);
    if(output.value<0 || call3(Q9A_I_WRITE,(uint64_t)output.value,(uint64_t)data_load.value,4).value!=4 ||
        call(Q9A_UNLINK,(uint64_t)data_load.value,0).value || loader_present("diskhello",0,0)) return 184;
    if(call3(Q9A_I_WRITE,(uint64_t)output.value,(uint64_t)data_load.value,4).value!=-225 ||
        call(Q9A_I_CLOSE,(uint64_t)output.value,0).value) return 185;
    if(call(Q9A_LOAD,(uintptr_t)"/dd/from-data",4).value>=0) return 182;
    struct result loaded=call(Q9A_LOAD,(uintptr_t)"diskhello",0);
    uint64_t address=0; uint32_t links=0;
    if(loaded.value<=0 || !loaded.extra || !loader_present("diskhello",&links,&address) || links!=1 || address!=(uint64_t)loaded.value || (address&4095)) return 167;
    if(call(Q9A_LOAD,(uintptr_t)"bundle",4).value!=-209 || loader_present("diskother",0,0)) return 183;
    struct result again=call(Q9A_LOAD,(uintptr_t)"diskhello",4);
    if(again.value!=loaded.value || !loader_present("diskhello",&links,0) || links!=2 || call(Q9A_UNLINK,(uint64_t)again.value,0).value) return 168;
    link=call(Q9A_LINK,(uintptr_t)"DISKHELLO",0x0101);
    if(link.value!=loaded.value || call(Q9A_UNLINK,(uint64_t)link.value,0).value) return 169;
    struct result a=fork_program_paths("diskhello","delay",3), b=fork_program_paths("diskhello","delay",3);
    if(a.value<=0 || b.value<=0 || !loader_present("diskhello",&links,0) || links!=3) return 170;
    if(call(Q9A_UNLINK,(uint64_t)loaded.value,0).value || !loader_present("diskhello",&links,0) || links!=2) return 171;
    if(call(Q9A_UNLINK,(uint64_t)loaded.value,0).value!=-221) return 172;
    if(call(Q9A_WAIT,(uint64_t)a.value,0).extra || call(Q9A_WAIT,(uint64_t)b.value,0).extra || loader_present("diskhello",0,0)) return 173;
    for(unsigned int i=0;i<20;i++) {
        a=fork_program_paths("diskhello","repeat",3);
        if(a.value<=0 || call(Q9A_WAIT,(uint64_t)a.value,0).extra || loader_present("diskhello",0,0)) return 174;
    }
    loaded=call(Q9A_LOAD,(uintptr_t)"bundle",4);
    if(loaded.value<=0 || !loader_present("diskother",&links,&address) || links || (address&4095)) return 175;
    link=call(Q9A_LINK,(uintptr_t)"diskother",0x0101);
    if(link.value!=(int64_t)address || call(Q9A_UNLINK,(uint64_t)loaded.value,0).value || !loader_present("diskhello",&links,0) || links) return 176;
    if(call(Q9A_UNLINK,(uint64_t)link.value,0).value || loader_present("diskhello",0,0) || loader_present("diskother",0,0)) return 177;
    a=fork_program_paths("probe","loader-leak",3);
    if(a.value<=0 || call(Q9A_WAIT,(uint64_t)a.value,0).extra ||
        !loader_present("diskhello",&links,&address) || links!=2 || !loader_present("diskother",&links,0) || links!=1) return 178;
    /* Another process releases the child's surviving explicit links by address. */
    if(call(Q9A_UNLINK,address,0).value || call(Q9A_UNLINK,address,0).value ||
       !loader_present("diskother",0,&address) || call(Q9A_UNLINK,address,0).value || loader_present("diskhello",0,0) || loader_present("diskother",0,0)) return 178;
    call(Q9A_MEMORY,(uintptr_t)&after,0);
    if(after.free!=before.free) return 179;
    /* The largest module file loads (enough free RAM, no pressure) and keeps its size. */
    struct q9a_memory roomy,holding;
    if(call(Q9A_MEMORY,(uintptr_t)&roomy,0).value) return 199;
    loaded=call(Q9A_LOAD,(uintptr_t)"largest",4);   /* file "largest", module "diskhello" */
    if(loaded.value<=0 || ((uint64_t)loaded.value&4095) || call(Q9A_MEMORY,(uintptr_t)&holding,0).value ||
        roomy.free-holding.free<LARGEST_MODULE || call(Q9A_UNLINK,(uint64_t)loaded.value,0).value ||
        loader_present("diskhello",0,0)) return 199;
    if(call(Q9A_MEMORY,(uintptr_t)&after,0).value || after.free!=roomy.free) return 199;
    /* A 256 KiB module must load with less than two images worth of free RAM. */
    struct result pressure[Q9A_MAX_MEMORY_BLOCKS];unsigned int held=0;
    struct q9a_memory constrained=before,retained;
    while(constrained.free>320*1024) {
        uint64_t amount=constrained.free-320*1024;
        if(amount>constrained.largest) amount=constrained.largest;
        if(!amount || held==Q9A_MAX_MEMORY_BLOCKS) return 195;
        pressure[held]=request_memory((uint32_t)amount,0);
        if(pressure[held++].value<=0 || call(Q9A_MEMORY,(uintptr_t)&constrained,0).value) return 196;
    }
    loaded=call(Q9A_LOAD,(uintptr_t)"pressure",4);
    if(loaded.value<=0 || ((uint64_t)loaded.value&4095) ||
        call(Q9A_MEMORY,(uintptr_t)&retained,0).value) return 197;
    uint64_t used=constrained.free-retained.free;
    if(used<262144 || used>262144+256 || call(Q9A_UNLINK,(uint64_t)loaded.value,0).value) return 198;
    for(unsigned int i=0;i<held;i++)
        if(return_memory((void *)(uintptr_t)pressure[i].value,(uint32_t)pressure[i].extra).value) return 198;
    if(call(Q9A_MEMORY,(uintptr_t)&after,0).value || after.free!=before.free) return 198;
    put("256 KiB module loaded with 320 KiB free; retained bytes ");number(used);put("\r\n");
    put("module loader PASS\r\n"); return 0;
}
static int loader_leak(void)
{
    struct result a=call(Q9A_LOAD,(uintptr_t)"bundle",0);
    if(a.value<=0 || call(Q9A_LINK,(uintptr_t)"diskhello",0).value!=a.value ||
        call(Q9A_LINK,(uintptr_t)"diskother",0).value<=0) return 180;
    return 0; /* Explicit links must survive exit; the parent releases them. */
}

static int sticky_pressure(void)
{
    uint64_t blocks[Q9A_MAX_MEMORY_BLOCKS], sizes[Q9A_MAX_MEMORY_BLOCKS];
    unsigned int count=0;
    int idle=loader_present("stickymod",0,0), busy=loader_present("stickyaux",0,0);
    for (;count<Q9A_MAX_MEMORY_BLOCKS;count++) {
        struct q9a_memory memory;
        if (call(Q9A_MEMORY,(uintptr_t)&memory,0).value) return 180;
        struct result block=request_memory(memory.largest?UINT32_MAX:16,0);
        if (block.value==-207) break;
        if (block.value<=0) return 181;
        blocks[count]=(uint64_t)block.value;sizes[count]=block.extra;
    }
    if (count==Q9A_MAX_MEMORY_BLOCKS) return 182;
    int bad=(idle && !busy && loader_present("stickymod",0,0)) ||
        (busy && !loader_present("stickyaux",0,0));
    while(count) { count--; if (return_memory((void *)(uintptr_t)blocks[count],(uint32_t)sizes[count]).value) return 183; }
    if (bad) return 184;
    put("sticky pressure PASS\r\n");return 0;
}

static int sticky_unlink(void)
{
    struct result loaded=call(Q9A_LOAD,(uintptr_t)"sticky-single",4);
    if(loaded.value<=0 || call(Q9A_UNLINK,(uint64_t)loaded.value,0).value) return 185;
    uint32_t links;
    if(!loader_present("stickymod",&links,0) || links) return 186;
    if(call(Q9A_SUSER,0x10002,0).value || call(Q9A_UNLINK,(uint64_t)loaded.value,0).value!=-164 ||
        call(Q9A_SUSER,0,0).value) return 187;
    if(call(Q9A_UNLINK,(uint64_t)loaded.value,0).value || loader_present("stickymod",0,0)) return 188;
    put("sticky address unlink PASS\r\n"); return 0;
}

static int loader_growth(void)
{
    struct result old=call(Q9A_LINK,(uintptr_t)"growth000",0);
    struct result own=call(Q9A_LINK,(uintptr_t)"probe",0);
    if(old.value<=0 || own.value<=0) return 190;
    struct result loaded=call(Q9A_LOAD,(uintptr_t)"growth-b",4|Q9A_LOAD_STICKY);
    if(loaded.value<=0) return 191;
    uint32_t links; uint64_t address;
    if(!loader_present("growth000",&links,&address) || address!=(uint64_t)old.value || links!=2 ||
        !loader_present("stickymod",&links,0) || links!=UINT32_MAX ||
        !loader_present("stickyaux",&links,0) || links!=1) return 192;
    struct result high=call(Q9A_LINK,(uintptr_t)"expanded299",0);
    if(call(Q9A_SUSER,0,0).value) return 194;
    struct result output=call(Q9A_I_CREATE,(uintptr_t)"/dd/growth-header",2);
    if(output.value<0 || call3(Q9A_I_WRITE,(uint64_t)output.value,(uint64_t)high.value,4).value!=4 ||
        call(Q9A_I_CLOSE,(uint64_t)output.value,0).value) return 195;
    if(high.value<=0 || !loader_present("expanded299",&links,0) || links!=1 ||
        call(Q9A_UNLINK,(uint64_t)own.value,0).value) return 193;
    /* Explicit old and high-slot links survive exit after directory moves. */
    put("module growth PASS\r\n");return 0;
}

/* Driven by the host lifetime tests; no KEEP flags are used here. */
static int loader_lifetime(const char *mode)
{
    if(equal(mode,"links-denied")) {
        uint64_t address;
        if(call(Q9A_SUSER,0x10002,0).value || !loader_present("restricted",0,&address)) return 180;
        if(call(Q9A_LINK,(uintptr_t)"restricted",0).value!=-164 ||
           call(Q9A_UNLOAD,(uintptr_t)"restricted",0).value!=-164 ||
           call(Q9A_UNLINK,address,0).value!=-164 || call3(Q9A_I_WRITE,1,address,4).value!=-225) return 181;
        put("module permissions PASS\r\n");return 0;
    }
    if(equal(mode,"links-unlink-user")) {
        if(call(Q9A_SUSER,0x10003,0).value) return 180;
        if(call(Q9A_UNLOAD,(uintptr_t)"diskhello",0).value) return 181;
        put("non-root unlink PASS\r\n");return 0;
    }
    if(equal(mode,"links-self")) {
        if(call(Q9A_LINK,(uintptr_t)"probe",0).value<=0) return 180;
        return 0;
    }
    if(equal(mode,"links-user") && call(Q9A_SUSER,0x10002,0).value) return 180;
    struct result link=call(Q9A_LOAD,(uintptr_t)"diskhello",0);
    if(link.value<=0) return 180;
    if(equal(mode,"links-user") && call(Q9A_LINK,(uintptr_t)"diskhello",0).value!=link.value) return 181;
    if(equal(mode,"links-kill")) { put("explicit link ready\r\n");call(Q9A_SLEEP,0,0);return 181; }
    if(equal(mode,"links-fault")) { *(volatile uint64_t *)(uintptr_t)UINT64_MAX=0;return 181; }
    if(equal(mode,"links-chain")) {
        struct q9a_fork_request request={.mod_name=(uintptr_t)"version",.path_count=3};
        chain_program(&request);
    }
    return 0;
}
