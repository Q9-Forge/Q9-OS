/* OS-9 scheduling policy and suspend/reactivate integration checks. */
static int scheduler_info(uint32_t pid, struct q9a_process *p)
{
    for (unsigned int i=0;!call(Q9A_PROCESS,i,(uintptr_t)p).value;i++) if (p->pid==pid) return 1;
    return 0;
}
static int scheduler_state(uint32_t pid, uint32_t state)
{
    for (unsigned int i=0;i<200;i++) {
        struct q9a_process p;
        if (!scheduler_info(pid,&p)) return 0;
        if (p.state==state) return 1;
        call(Q9A_SLEEP,2,0);
    }
    return 0;
}
static int64_t scheduler_fork(const char *args, uint16_t priority)
{
    struct q9a_fork_request request={.mod_name=(uintptr_t)"probe",.params=(uintptr_t)args,
        .param_size=(uint32_t)length(args),.path_count=3,.priority=priority};
    return call(Q9A_FORK,(uintptr_t)&request,0).value;
}
static int scheduler_set(uint32_t offset, uint16_t value)
{ return (int)call3(Q9A_SETSYS,offset,2,value).value; }
static void scheduler_intercept(uint32_t code, uint32_t pending)
{
    (void)code; (void)pending;
    call(Q9A_SSPD,0,0);
    sig_count++;
}
static void scheduler_stop_handler(uint32_t code, uint32_t pending)
{ (void)code; (void)pending; sig_count=1; }
static int scheduler_child(const char *args, const struct q9a_fork_params *startup)
{
    if (equal(args,"sched-registers")) {
        if (intercept(scheduler_stop_handler).value) return 190;
        register uint64_t a __asm__("x0")=0x1234, b __asm__("x1")=0x5678, c __asm__("x2")=0x9abc;
        __asm__ volatile("1: ldr w3,[%3]; cbz w3,1b" : "+r"(a), "+r"(b), "+r"(c) : "r"(&sig_count) : "x3", "memory", "cc");
        return a==0x1234 && b==0x5678 && c==0x9abc?23:191;
    }
    if (equal(args,"sched-gate") || equal(args,"sched-priority-gate")) {
        int priority_gate=equal(args,"sched-priority-gate");
        uint32_t parent=sig_parent(startup->proc_id);
        call(Q9A_SLEEP,5,0);
        struct q9a_process first,second;
        if (!scheduler_info(parent,&first) || first.state!=Q9A_READY ||
            first.priority!=(unsigned int)(priority_gate?99:280)) return 184;
        call(Q9A_SLEEP,5,0);
        if (!scheduler_info(parent,&second) || first.calls!=second.calls || first.queue_age!=second.queue_age) return 185;
        if (priority_gate) return call(Q9A_SPRIOR,parent,280).value?186:23;
        return scheduler_set(Q9A_SYS_MIN_PRIORITY,100)?187:23;
    }
    if (equal(args,"sched-loop")) for (;;) call(Q9A_YIELD,0,0);
    if (equal(args,"sched-self")) { call(Q9A_SSPD,0,0); return 23; }
    if (equal(args,"sched-sleep")) { call(Q9A_SLEEP,0,0); return 23; }
    if (equal(args,"sched-read")) {
        char buffer[16];
        return call3(Q9A_I_READLN,0,(uintptr_t)buffer,sizeof(buffer)).value==-233?23:150;
    }
    if (equal(args,"sched-wait")) {
        int64_t child=scheduler_fork("sched-sleep",128);
        if (child<=0 || call(Q9A_WAIT,(uint64_t)child,0).value) return 151;
        return process_reap(child,4)?23:152;
    }
    if (equal(args,"sched-icpt")) {
        if (intercept(scheduler_intercept).value || call(Q9A_SEND,startup->proc_id,777).value || sig_count!=1) return 153;
        return 23;
    }
    if (equal(args,"sched-owner")) {
        if (call(Q9A_SUSER,0x10002,0).value) return 154;
        uint32_t parent=sig_parent(startup->proc_id);
        if (call(Q9A_SSPD,parent,0).value!=-224 || call(Q9A_APROC,parent,0).value!=-164 ||
            call3(Q9A_SETSYS,Q9A_SYS_MAX_AGE,2,140).value!=-164 ||
            call(Q9A_GETSYS,Q9A_SYS_MAX_AGE,2).value<0) return 155;
        int64_t child=scheduler_fork("sched-self",128);
        if (child<=0 || !scheduler_state((uint32_t)child,Q9A_SUSPENDED) ||
            call(Q9A_APROC,(uint64_t)child,0).value || !process_reap(child,23)) return 156;
        return 0;
    }
    return 157;
}
static int scheduler_config_test(const struct q9a_fork_params *startup)
{
    if (startup->priority!=120 || call(Q9A_GETSYS,Q9A_SYS_MIN_PRIORITY,2).value!=100 ||
        call(Q9A_GETSYS,Q9A_SYS_MAX_AGE,2).value!=140) return 158;
    put("Scheduler init settings PASS\r\n"); call(Q9A_POWER,0,0); return 0;
}
static int scheduler_test(const struct q9a_fork_params *startup)
{
    uint16_t minimum=(uint16_t)call(Q9A_GETSYS,Q9A_SYS_MIN_PRIORITY,2).value;
    uint16_t maximum=(uint16_t)call(Q9A_GETSYS,Q9A_SYS_MAX_AGE,2).value;
    if (call(Q9A_SSPD,UINT64_MAX,0).value!=-225 || call(Q9A_SSPD,999,0).value!=-224 ||
        call(Q9A_APROC,startup->proc_id,0).value!=-224 || call(Q9A_APROC,0,0).value!=-224 ||
        call(Q9A_GETSYS,Q9A_SYS_MIN_PRIORITY,1).value!=-225 || call(Q9A_GETSYS,0,2).value!=-225 ||
        call3(Q9A_SETSYS,Q9A_SYS_MAX_AGE,2,65536).value!=-225) return 160;
    struct q9a_memory before,after;
    call(Q9A_MEMORY,(uintptr_t)&before,0);
    int64_t child=scheduler_fork("sched-owner",128);
    if (!process_reap(child,0)) return 161;
    const char *modes[]={"sched-self","sched-icpt","sched-sleep","sched-read"};
    for (unsigned int i=0;i<4;i++) {
        child=scheduler_fork(modes[i],128);
        if (child<=0) return 162;
        if (i==2 && (!scheduler_state((uint32_t)child,Q9A_SLEEPING) || call(Q9A_SSPD,(uint64_t)child,0).value)) return 163;
        if (i==3 && (!scheduler_state((uint32_t)child,Q9A_READING) || call(Q9A_SSPD,(uint64_t)child,0).value)) return 164;
        if (!scheduler_state((uint32_t)child,Q9A_SUSPENDED) || call(Q9A_SSPD,(uint64_t)child,0).value) return 165;
        struct q9a_process first,second;
        if (!scheduler_info((uint32_t)child,&first)) return 166;
        call(Q9A_SLEEP,6,0);
        if (!scheduler_info((uint32_t)child,&second) || first.calls!=second.calls || first.user_ticks!=second.user_ticks ||
            (i==3?call(Q9A_SEND,(uint64_t)child,1).value:call(Q9A_APROC,(uint64_t)child,0).value) ||
            !process_reap(child,23)) return 167;
    }
    child=scheduler_fork("sched-registers",128);
    if (child<=0) return 192;
    struct q9a_process running;
    unsigned int attempts=0;
    do {
        if (++attempts>200 || !scheduler_info((uint32_t)child,&running)) return 193;
        call(Q9A_SLEEP,2,0);
    } while (!running.user_ticks || running.last_service!=Q9A_ICPT);
    if (call(Q9A_SSPD,(uint64_t)child,0).value || call(Q9A_SEND,(uint64_t)child,1).value ||
        call(Q9A_SEND,(uint64_t)child,777).value || !process_reap(child,23)) return 194;
    child=scheduler_fork("sched-sleep",128);
    if (child<=0 || !scheduler_state((uint32_t)child,Q9A_SLEEPING) || call(Q9A_APROC,(uint64_t)child,0).value ||
        !process_reap(child,23)) return 168;
    child=scheduler_fork("sched-wait",128);
    if (child<=0 || !scheduler_state((uint32_t)child,Q9A_WAITING) || call(Q9A_SSPD,(uint64_t)child,0).value) return 169;
    struct q9a_process grandchild; unsigned int index=0;
    do { if (call(Q9A_PROCESS,index++,(uintptr_t)&grandchild).value) return 170; } while (grandchild.parent!=child);
    if (call(Q9A_SEND,grandchild.pid,4).value || call(Q9A_APROC,(uint64_t)child,0).value || !process_reap(child,23)) return 171;
    const unsigned int signals[]={1,3,4};
    for (unsigned int i=0;i<3;i++) {
        child=scheduler_fork("sched-self",128);
        if (child<=0 || !scheduler_state((uint32_t)child,Q9A_SUSPENDED) ||
            call(Q9A_SEND,(uint64_t)child,signals[i]).value || !process_reap(child,i?signals[i]:23)) return 172;
    }
    /* Controller stays above every cutoff and wakes to inspect CPU use. */
    if (call(Q9A_SPRIOR,startup->proc_id,280).value || scheduler_set(Q9A_SYS_MIN_PRIORITY,100) ||
        scheduler_set(Q9A_SYS_MAX_AGE,140)) return 173;
    child=scheduler_fork("sched-gate",300);
    if (child<=0 || scheduler_set(Q9A_SYS_MIN_PRIORITY,281) || !process_reap(child,23)) return 188;
    child=scheduler_fork("sched-priority-gate",300);
    if (child<=0 || call(Q9A_SPRIOR,startup->proc_id,99).value || !process_reap(child,23)) return 189;
    int64_t frozen=scheduler_fork("sched-loop",99), low=scheduler_fork("sched-loop",100);
    if (frozen<=0 || low<=0) return 174;
    call(Q9A_SLEEP,7,0);
    struct q9a_process info;
    if (!scheduler_info((uint32_t)frozen,&info) || info.calls || info.queue_age!=99 ||
        !scheduler_info((uint32_t)low,&info) || !info.calls || info.queue_age>140) return 175;
    if (call(Q9A_SPRIOR,(uint64_t)frozen,100).value) return 176;
    call(Q9A_SLEEP,5,0);
    if (!scheduler_info((uint32_t)frozen,&info) || !info.calls || info.queue_age>140 ||
        call(Q9A_SEND,(uint64_t)frozen,4).value || call(Q9A_SEND,(uint64_t)low,4).value ||
        !process_reap(frozen,4) || !process_reap(low,4)) return 177;
    int64_t high=scheduler_fork("sched-loop",200), lower=scheduler_fork("sched-loop",190);
    if (high<=0 || lower<=0) return 178;
    call(Q9A_SLEEP,7,0);
    if (!scheduler_info((uint32_t)lower,&info) || info.calls || info.queue_age!=190 ||
        !scheduler_info((uint32_t)high,&info) || !info.calls || info.queue_age!=200) return 179;
    if (call(Q9A_SEND,(uint64_t)high,4).value || !process_reap(high,4)) return 180;
    call(Q9A_SLEEP,5,0);
    if (!scheduler_info((uint32_t)lower,&info) || !info.calls || call(Q9A_SEND,(uint64_t)lower,4).value ||
        !process_reap(lower,4)) return 181;
    if (scheduler_set(Q9A_SYS_MIN_PRIORITY,minimum) || scheduler_set(Q9A_SYS_MAX_AGE,maximum) ||
        call(Q9A_SPRIOR,startup->proc_id,startup->priority).value) return 182;
    call(Q9A_MEMORY,(uintptr_t)&after,0);
    if (before.free!=after.free) return 183;
    put("scheduler services PASS\r\n"); return 0;
}
