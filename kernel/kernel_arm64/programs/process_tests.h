/* Reference-driven process service checks; driven by module_loading_test.py. */
struct chain_payload {
    char mode[16];
    uint32_t pid, parent, owner, count, children[32];
};
static int identity(struct q9a_identity *id)
{ return (int)call(Q9A_ID,(uintptr_t)id,0).value; }
static int process_reap(int64_t child, unsigned int status)
{
    if (child<=0) { put("process fork error ");number((uint64_t)-child);put("\r\n");return 0; }
    struct wait_result waited=wait_for((uint32_t)child,0);
    if (waited.pid==child && waited.status==status) return 1;
    put("process child ");number((uint64_t)child);put(" status ");number(waited.status);
    put(" expected ");number(status);put("\r\n");return 0;
}
static __attribute__((noreturn)) void process_chain(const char *name, const void *params, unsigned int size, unsigned int paths, unsigned int priority)
{
    struct q9a_fork_request request={.mod_name=(uintptr_t)name,.params=(uintptr_t)params,
        .param_size=size,.path_count=(uint16_t)paths,.priority=(uint16_t)priority};
    chain_program(&request);
}
static void process_chain_intercept(uint32_t code, uint32_t pending)
{
    (void)code; (void)pending;
    process_chain("probe","proc-after-icpt",16,3,0);
}
static int process_child(const char *args, const struct q9a_fork_params *startup)
{
    struct q9a_identity id;
    if (identity(&id) || id.pid!=startup->proc_id || id.owner!=startup->owner ||
        id.schedule) return 101;
    if (equal(args,"proc-orphan-parent")) {
        if (fork_program_paths("probe","proc-orphan-child",0).value<=0) return 146;
        call(Q9A_SLEEP,0,0); return 0;
    }
    if (equal(args,"proc-orphan-child")) { call(Q9A_SLEEP,0,0); return 0; }
    if (equal(args,"proc-wait")) { call(Q9A_SLEEP,0,0); return 102; }
    if (equal(args,"proc-child")) { call(Q9A_SLEEP,3,0); return 23; }
    if (equal(args,"proc-owner-child")) return id.owner==0x10002?0:103;
    if (equal(args,"proc-disk")) process_chain("/dd/CMDS/owned","proc-owned",11,3,0);
    if (equal(args,"proc-solo")) {
        struct chain_payload next;
        for (unsigned int i=0;i<sizeof(next);i++) ((volatile unsigned char *)&next)[i]=0;
        const char *mode="proc-solo";
        for (unsigned int i=0;mode[i];i++) ((volatile char *)next.mode)[i]=mode[i];
        next.pid=id.pid;
        next.count=3;
        if (startup->param_size==sizeof(next)) {
            const struct chain_payload *previous=(const void *)args;
            if (previous->pid!=id.pid || previous->count>3) return 143;
            if (!previous->count) return 0;
            next.count=previous->count-1;
        }
        process_chain("/dd/CMDS/alone",&next,sizeof(next),3,0);
    }
    if (equal(args,"proc-owned")) {
        uint32_t parent=sig_parent(id.pid);
        struct result other=fork_program_paths("probe","proc-wait",0);
        if (other.value<=0 || call(Q9A_SUSER,0x10003,0).value) return 104;
        if (call(Q9A_SUSER,0x20003,0).value!=-164 || call(Q9A_SUSER,0,0).value!=-164 ||
            call(Q9A_SPRIOR,parent,1).value!=-224 || call(Q9A_SPRIOR,(uint64_t)other.value,1).value!=-224 ||
            call(Q9A_LINK,(uintptr_t)"probe",Q9A_LINK_KEEP).value!=-164) return 105;
        if (call(Q9A_SUSER,0x10002,0).value || identity(&id) || id.owner!=0x10002 ||
            call(Q9A_SPRIOR,id.pid,129).value) return 106;
        if (!process_reap(fork_program_paths("procs","",3).value,0)) return 145;
        struct result same=fork_program_paths("probe","proc-wait",0);
        if (same.value<=0 || call(Q9A_SPRIOR,(uint64_t)same.value,130).value ||
            call(Q9A_SEND,(uint64_t)same.value,4).value || !process_reap(same.value,4)) return 107;
        if (!process_reap(fork_program_paths("probe","proc-owner-child",0).value,0)) return 108;
        /* A group-zero primary module may change owner even for a non-root caller. */
        process_chain("probe","proc-elevate",13,3,0);
    }
    if (equal(args,"proc-elevate")) {
        if (id.owner!=0x10002 || call(Q9A_SUSER,7,0).value || identity(&id) || id.owner!=7) return 109;
        /* Group zero with a nonzero user still has privilege over other owners. */
        if (call(Q9A_SPRIOR,sig_parent(id.pid),128).value) return 110;
        struct q9a_process child;
        for (unsigned int i=0;!call(Q9A_PROCESS,i,(uintptr_t)&child).value;i++) {
            if (child.parent==id.pid && (call(Q9A_SEND,child.pid,4).value || !process_reap(child.pid,4))) return 127;
        }
        return 0;
    }
    if (equal(args,"proc-icpt")) {
        if (intercept(process_chain_intercept).value) return 128;
        call(Q9A_SEND,id.pid,777); return 129;
    }
    if (equal(args,"proc-after-icpt")) {
        if (call(Q9A_RTE,0,0).value!=-225) return 141;
        call(Q9A_SEND,id.pid,3); return 142;
    }
    if (equal(args,"proc-bad-name")) process_chain("/dd/CMDS/no-such-program","",0,3,0);
    if (equal(args,"proc-bad-crc")) process_chain("/dd/CMDS/bad-crc","",0,3,0);
    if (equal(args,"proc-bad-args")) { call(Q9A_CHAIN,0,0); return 111; }
    if (equal(args,"proc-no-memory")) {
        struct q9a_fork_request large={.mod_name=(uintptr_t)"probe",.path_count=3,.mem_size=Q9A_MAX_EXTRA_MEMORY};
        chain_program(&large);
    }
    if (equal(args,"proc-wrong-type")) process_chain("/dd/CMDS/data-only","",0,3,0);
    if (equal(args,"proc-bad-mode")) {
        struct q9a_fork_request bad={.mod_name=(uintptr_t)"probe",.path_count=33};
        chain_program(&bad);
    }
    if (equal(args,"proc-chain") || equal(args,"proc-many")) {
        int full=equal(args,"proc-many");
        struct chain_payload payload;
        for (unsigned int i=0;i<sizeof(payload);i++) ((volatile unsigned char *)&payload)[i]=0;
        const char *mode="proc-replaced";
        for (unsigned int i=0;mode[i];i++) ((volatile char *)payload.mode)[i]=mode[i];
        payload.pid=id.pid; payload.parent=sig_parent(id.pid); payload.owner=id.owner;
        if (full) {
            /* Cross the old process limit while retaining room for chain data. */
            while(payload.count<18) {
                struct result child=fork_program_paths("probe","proc-wait",0);
                if (child.value<=0) return 112;
                payload.children[payload.count++]=(uint32_t)child.value;
            }
            if (!payload.count) return 113;
        } else {
            struct result child=fork_program_paths("probe","proc-child",0);
            if (child.value<=0) return 114;
            payload.children[payload.count++]=(uint32_t)child.value;
        }
        if (call(Q9A_I_CHDIR,(uintptr_t)"/dd/CMDS",0).value) return 115;
        /* Pending deadly and ordinary signals and intercept contexts must disappear. */
        if (intercept(sig_handler).value || call(Q9A_SIGMASK,1,0).value ||
            call(Q9A_SEND,id.pid,3).value || call(Q9A_SEND,id.pid,777).value) return 116;
        initialized_counter=9; zero_counter=123; large_bss[999]=456;
        process_chain("probe",&payload,sizeof(payload),full?3:4,129);
    }
    if (equal(args,"proc-replaced")) {
        if (startup->param_size!=sizeof(struct chain_payload) || id.priority!=129 || !fresh_data()) return 117;
        const struct chain_payload *payload=(const void *)args;
        if (payload->pid!=id.pid || payload->parent!=sig_parent(id.pid) || payload->owner!=id.owner) return 118;
        struct q9a_directories dirs;
        if (call(Q9A_DIRECTORIES,(uintptr_t)&dirs,0).value || !equal(dirs.data,"/dd/CMDS") ||
            !equal(dirs.execution,"/dd/CMDS") || call(Q9A_RTE,0,0).value!=-225 ||
            call(Q9A_SIGMASK,0,0).value || sig_count) return 119;
        if (startup->path_count==4) {
            struct result dup=call(Q9A_I_DUP,3,0);
            if (dup.value<0 || call(Q9A_I_CLOSE,(uint64_t)dup.value,0).value || call(Q9A_I_DUP,4,0).value!=-201) return 121;
        }
        for (unsigned int i=0;i<payload->count;i++) {
            int full=startup->path_count==3;
            if (full && call(Q9A_SEND,payload->children[i],4).value) return 122;
            if (!process_reap(payload->children[i],full?4:23)) return 123;
        }
        if (call(Q9A_SEND,id.pid,3).value) return 124;
        return 125; /* Cleared intercept means S_INT cannot return here. */
    }
    return 126;
}
/* Exercise both killed and normally exiting parents and orphans. */
static int process_orphans(void)
{
    for (unsigned int killed=0;killed<2;killed++) {
        struct result parent=fork_program_paths("probe","proc-orphan-parent",0);
        if (parent.value<=0) return 0;
        uint32_t orphan=0;
        struct q9a_process p;
        /* Wait for both descendants to block before waking or killing either. */
        unsigned int parent_asleep=0;
        for (unsigned int attempt=0;attempt<100 && (!orphan || !parent_asleep);attempt++) {
            call(Q9A_SLEEP,1,0);
            for (unsigned int i=0;!call(Q9A_PROCESS,i,(uintptr_t)&p).value;i++) {
                if (p.parent==(uint32_t)parent.value && p.state==Q9A_SLEEPING) orphan=p.pid;
                if (p.pid==(uint32_t)parent.value && p.state==Q9A_SLEEPING) parent_asleep=1;
            }
        }
        if (!orphan || !parent_asleep || call(Q9A_SEND,(uint64_t)parent.value,killed?4:1).value ||
            !process_reap(parent.value,killed?4:0) || sig_parent(orphan)!=0) return 0;
        if (call(Q9A_SEND,orphan,killed?4:1).value) return 0;
        unsigned int present=1;
        for (unsigned int attempt=0;attempt<100 && present;attempt++) {
            call(Q9A_SLEEP,1,0); present=0;
            for (unsigned int i=0;!call(Q9A_PROCESS,i,(uintptr_t)&p).value;i++)
                if (p.pid==orphan) present=1;
        }
        if (present) return 0;
        /* Both slots must be reusable, with the lowest available PID first. */
        struct result reused=fork_program_paths("probe","proc-child",0);
        uint32_t lowest=(uint32_t)parent.value<orphan?(uint32_t)parent.value:orphan;
        if (reused.value!=lowest || !process_reap(reused.value,23)) return 0;
    }
    return 1;
}
static volatile unsigned int process_notified;
static void process_notification(uint32_t code, uint32_t pending)
{ (void)pending; if (code==600) process_notified++; }
static int process_notifications(void)
{
    process_notified=0;
    if (intercept(process_notification).value) return 0;
    for (unsigned int mode=0;mode<3;mode++) {
        struct result child=fork_program_paths("probe","proc-child",0);
        if (child.value<=0) return 0;
        if (mode==1) call(Q9A_SLEEP,10,0); /* Registration after death signals immediately. */
        if (call3(Q9A_WAITID,(uint64_t)child.value,600,Q9A_WT_SIGNAL).value) return 0;
        if (mode==2 && call3(Q9A_WAITID,(uint64_t)child.value,0,Q9A_WT_RELEASE).value) return 0;
        call(Q9A_SLEEP,10,0);
        if (process_notified!=(mode?2:1) || !process_reap(child.value,23)) return 0;
    }
    struct result child=fork_program_paths("probe","proc-child",0);
    struct result result=call4(Q9A_WAITID,(uint64_t)child.value,0,0,0);
    if (child.value<=0 || result.value!=child.value || result.extra!=23 ||
        call3(Q9A_WAITID,(uint64_t)child.value,600,Q9A_WT_SIGNAL).value!=-224 ||
        call3(Q9A_WAITID,0,600,Q9A_WT_SIGNAL).value!=-225 || intercept(0).value) return 0;
    /* A registered child signal interrupts a targeted wait with EOS_BSIG. */
    if (intercept(process_notification).value) return 0;
    struct result waiting=fork_program_paths("probe","proc-wait",0);
    child=fork_program_paths("probe","proc-child",0);
    if (waiting.value<=0 || child.value<=0 ||
        call3(Q9A_WAITID,(uint64_t)child.value,600,Q9A_WT_SIGNAL).value) return 0;
    result=call4(Q9A_WAITID,(uint64_t)waiting.value,0,0,0);
    if (result.value!=-233 || result.extra!=600 || !process_reap(child.value,23) ||
        call(Q9A_SEND,(uint64_t)waiting.value,4).value || !process_reap(waiting.value,4) ||
        intercept(0).value) return 0;
    return 1;
}
static int process_test(const struct q9a_fork_params *startup)
{
    struct q9a_identity id;
    if (identity(&id) || id.pid!=startup->proc_id || id.owner!=startup->owner ||
        id.priority!=startup->priority || id.schedule) return 130;
    if (call(Q9A_ID,0,0).value!=-210 || call(Q9A_ID,(uintptr_t)"read only",0).value!=-210 ||
        call(Q9A_SPRIOR,0,1).value!=-224 || call(Q9A_SPRIOR,UINT64_MAX,1).value!=-224 ||
        call(Q9A_SPRIOR,id.pid,65536).value!=-225 || call(Q9A_SUSER,UINT64_MAX,0).value!=-225) return 131;
    if (call(Q9A_SPRIOR,id.pid,65535).value || identity(&id) || id.priority!=65535 ||
        call(Q9A_SPRIOR,id.pid,0).value || identity(&id) || id.priority ||
        call(Q9A_SPRIOR,id.pid,startup->priority).value) return 132;
    /* Warm expansion once; retained PID indexes are reusable system storage. */
    if (!process_reap(fork_program_paths("probe","proc-many",3).value,3)) return 137;
    struct q9a_memory before,after;
    if (call(Q9A_MEMORY,(uintptr_t)&before,0).value) return 133;
    if (!process_orphans()) return 147;
    if (!process_notifications()) return 148;
    /* Test group-zero user privilege, primary-owner privilege and non-root restrictions. */
    if (call(Q9A_SUSER,7,0).value || !process_reap(fork_program_paths("probe","proc-disk",3).value,0) ||
        call(Q9A_SUSER,0,0).value) return 134;
    if (!process_reap(fork_program_paths("/dd/CMDS/alone","proc-solo",3).value,0)) return 144;
    struct result term=call(Q9A_I_OPEN,(uintptr_t)"/term",2), extra=call(Q9A_I_DUP,1,0);
    if (term.value!=3 || extra.value!=4) return 135;
    for (unsigned int i=0;i<3;i++) {
        if (!process_reap(fork_program_paths("probe","proc-chain",5).value,3)) return 136;
    }
    if (!process_reap(fork_program_paths("probe","proc-many",3).value,3) ||
        !process_reap(fork_program_paths("probe","proc-icpt",3).value,3)) return 137;
    const char *failures[]={"proc-bad-name","proc-bad-crc","proc-bad-args","proc-bad-mode","proc-no-memory","proc-wrong-type"};
    const unsigned int statuses[]={216,232,225,225,207,234};
    for (unsigned int i=0;i<sizeof(statuses)/sizeof(statuses[0]);i++) {
        struct result holding={0};
        if(i==4) {
            /* Leave room to fork, but not for Chain's 16 MiB request. This
               must exercise ENOMEM even when the loader supplies >16 MiB. */
            struct q9a_memory available;
            if(call(Q9A_MEMORY,(uintptr_t)&available,0).value || available.largest<=1024*1024) return 138;
            holding=request_memory((uint32_t)(available.largest-1024*1024),0);
            if(holding.value<=0) return 138;
        }
        int passed=process_reap(fork_program_paths("probe",failures[i],3).value,statuses[i]);
        if(holding.value && return_memory((void *)(uintptr_t)holding.value,(uint32_t)holding.extra).value) return 138;
        if(!passed) return 138;
    }
    if (call(Q9A_I_CLOSE,3,0).value || call(Q9A_I_CLOSE,4,0).value) return 139;
    if (call(Q9A_MEMORY,(uintptr_t)&after,0).value || before.free!=after.free) return 140;
    put("process services PASS\r\n"); return 0;
}
