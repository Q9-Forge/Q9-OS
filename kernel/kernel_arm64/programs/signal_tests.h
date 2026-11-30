/* Guest-side signal and timed-wait conformance checks, built into probe. */
static volatile uint32_t sig_seen[64], sig_pending[64], sig_count, sig_active, sig_peak, sig_mode, sig_error;
static uint32_t sig_self;
static void sig_handler(uint32_t code, uint32_t pending)
{
    sig_active++; if (sig_active>sig_peak) sig_peak=sig_active;
    uint32_t index=sig_count++;
    if (index<64) { sig_seen[index]=code; sig_pending[index]=pending; }
    if (code==700) {
        if (call(Q9A_SEND,sig_self,701).value || sig_count!=1) sig_error=1;
        if (sig_mode==2 && call(Q9A_SIGMASK,0,0).value) sig_error=2;
        if (sig_mode==3 && call(Q9A_SLEEP,1,0).value) sig_error=3;
    }
    if (code>=800 && code<806) {
        if (call(Q9A_SEND,sig_self,code+1).value || call(Q9A_SIGMASK,0,0).value) sig_error=4;
    }
    if (code==1005 && sig_mode==5) call(Q9A_SLEEP,11,0);
    if (code==1005 && sig_mode==6) {
        char byte;
        if (call3(Q9A_I_READ,0,(uintptr_t)&byte,1).value!=-250) sig_error=5;
    }
    sig_active--;
}
static void sig_reset(void)
{ sig_count=sig_active=sig_peak=sig_error=0; }
static uint32_t sig_parent(uint32_t self)
{
    struct q9a_process p;
    for (unsigned int i=0;!call(Q9A_PROCESS,i,(uintptr_t)&p).value;i++)
        if (p.pid==self) return p.parent;
    return 0;
}
static int signal_child(const char *args, const struct q9a_fork_params *startup)
{
    uint32_t parent=sig_parent(startup->proc_id);
    if (equal(args,"sig-self-kill")) { call(Q9A_SEND,startup->proc_id,Q9A_S_KILL); return 99; }
    if (equal(args,"sig-delay")) { call(Q9A_SLEEP,9,0); return 7; }
    if (equal(args,"sig-victim")) { call(Q9A_SLEEP,0,0); return 99; }
    if (equal(args,"sig-mask-kill")) {
        sig_self=startup->proc_id; intercept(sig_handler); call(Q9A_SIGMASK,1,0);
        put("signal masked child ready\r\n");
        for (;;) call(Q9A_YIELD,0,0);
    }
    if (equal(args,"sig-wake")) { call(Q9A_SLEEP,4,0); return call(Q9A_SEND,parent,Q9A_S_WAKE).value ? 90:0; }
    if (equal(args,"sig-wait")) {
        call(Q9A_SLEEP,4,0);
        if (call(Q9A_SEND,parent,1004).value) return 91;
        call(Q9A_SLEEP,6,0); return 8;
    }
    if (equal(args,"sig-read") || equal(args,"sig-console-worker")) {
        call(Q9A_SLEEP,equal(args,"sig-read")?4:51,0);
        if (call(Q9A_SEND,parent,1005).value) return 92;
        call(Q9A_SLEEP,5,0);
        return call(Q9A_SEND,parent,26).value ? 93:0;
    }
    return -1;
}
static int signal_console_test(const struct q9a_fork_params *startup)
{
    sig_self=startup->proc_id;
    if (intercept(sig_handler).value) return 101;
    struct result child=fork_program_paths("probe","sig-console-worker",3);
    if (child.value<0) return 102;
    put("signal console ready\r\n");
    char line[64];
    struct result read=call3(Q9A_I_READLN,0,(uintptr_t)line,sizeof(line));
    if (read.value!=-233 || read.extra!=26 || sig_count!=2 || sig_seen[0]!=1005 || sig_seen[1]!=26) return 103;
    if (call(Q9A_WAIT,(uint64_t)child.value,0).extra) return 104;
    put("signal read canceled; enter fresh line\r\n");
    read=call3(Q9A_I_READLN,0,(uintptr_t)line,sizeof(line));
    if (read.value!=6 || line[0]!='f' || line[1]!='r' || line[2]!='e' || line[3]!='s' || line[4]!='h' || line[5]!='\r') return 105;
    put("signal console PASS\r\n"); return 0;
}
static int signal_test(const struct q9a_fork_params *startup)
{
    sig_self=startup->proc_id;
    if (call(Q9A_RTE,0,0).value!=-225 || call(Q9A_SIGMASK,2,0).value!=-225 ||
        call3(Q9A_ICPT,1,0,(uintptr_t)q9a_signal_return).value!=-225 ||
        call3(Q9A_ICPT,(uintptr_t)sig_handler,0,1).value!=-225 ||
        call3(Q9A_ICPT,(uintptr_t)sig_handler,1,(uintptr_t)q9a_signal_return).value!=-225 ||
        intercept(sig_handler).value) return 110;
    if (call(Q9A_SEND,sig_self,0).value!=-225 || call(Q9A_SEND,UINT64_MAX,256).value!=-225 ||
        call(Q9A_SEND,9999,256).value!=-224 || call(Q9A_SEND,sig_self,UINT64_MAX).value!=-225) return 111;
    if (call(Q9A_SIGMASK,1,0).value || call(Q9A_SIGMASK,1,0).value || call(Q9A_SEND,sig_self,600).value || sig_count ||
        call(Q9A_SIGMASK,UINT64_MAX,0).value || sig_count || call(Q9A_SIGMASK,UINT32_MAX,0).value || sig_count!=1 || sig_seen[0]!=600) return 112;
    sig_reset();
    if (call(Q9A_SIGMASK,1,0).value) return 113;
    for (unsigned int i=0;i<31;i++) if(call(Q9A_SEND,sig_self,256+i).value) return 114;
    if (call(Q9A_SEND,sig_self,400).value!=-233 || call(Q9A_SEND,sig_self,26).value ||
        call(Q9A_SEND,sig_self,27).value!=-233 || sig_count) return 115;
    char pending_byte;
    struct result pending_read=call3(Q9A_I_READ,0,(uintptr_t)&pending_byte,1);
    if(pending_read.value!=-233 || pending_read.extra!=26 || call(Q9A_SIGMASK,0,0).value || sig_count!=32) return 150;
    for (unsigned int i=0;i<32;i++)
        if(sig_seen[i]!=(i==31?26:256+i) || sig_pending[i]!=31-i) return 116;
    for (sig_mode=1;sig_mode<=3;sig_mode++) {
        sig_reset();
        if (call(Q9A_SEND,sig_self,700).value || sig_count!=2 || sig_error || sig_active ||
            sig_peak!=(sig_mode==1?1U:2U) || sig_seen[0]!=700 || sig_seen[1]!=701) return 117;
    }
    sig_reset();
    if (call(Q9A_SEND,sig_self,800).value || sig_count!=7 || sig_peak!=4 || sig_active || sig_error) return 146;
    for (unsigned int i=0;i<7;i++) if(sig_seen[i]!=800+i) return 147;
    sig_mode=0; sig_reset();
    /* Intercepts may change flags/registers, but the interrupted frame must survive. */
    uint64_t flags, preserved;
    register uint64_t x0 __asm__("x0")=sig_self, x1 __asm__("x1")=900, x8 __asm__("x8")=Q9A_SEND;
    __asm__ volatile("mov x19, #1234; cmp x19, x19; svc #0; cset %0, eq; mov %1, x19"
        : "=r"(flags), "=r"(preserved), "+r"(x0), "+r"(x1) : "r"(x8) : "x19", "memory", "cc");
    if (x0 || flags!=1 || preserved!=1234 || sig_count!=1 || sig_seen[0]!=900) return 118;
    if (call(Q9A_SEND,sig_self,Q9A_S_WAKE).value || sig_count!=1 || call(Q9A_SEND,0,Q9A_S_WAKE).value) return 119;
    struct result child=fork_program_paths("probe","sig-wake",3);
    if(child.value<0) return 120;
    struct result slept=call(Q9A_SLEEP,0,0);
    if(slept.value || slept.extra!=Q9A_S_WAKE || sig_count!=1 || call(Q9A_WAIT,(uint64_t)child.value,0).extra) return 121;
    child=fork_program_paths("probe","sig-delay",3);
    if(child.value<0) return 122;
    struct wait_result wait=wait_for((uint32_t)child.value,1);
    if(wait.pid || wait.status || wait.ticks) return 123;
    uint64_t before=(uint64_t)call(Q9A_TICKS,0,0).value;
    wait=wait_for((uint32_t)child.value,3);
    if(wait.pid!=-0x70001 || wait.status || wait.ticks || (uint64_t)call(Q9A_TICKS,0,0).value-before<3) return 124;
    wait=wait_for((uint32_t)child.value,100);
    if(wait.pid!=child.value || wait.status!=7 || !wait.ticks || wait.ticks>=100) return 125;
    if(wait_for((uint32_t)child.value,0).pid!=-226) return 126;
    child=fork_program_paths("probe","sig-delay",3);
    before=(uint64_t)call(Q9A_TICKS,0,0).value;
    wait=wait_for((uint32_t)child.value,0x80000008U);
    if(wait.pid!=-0x70001 || wait.ticks || (uint64_t)call(Q9A_TICKS,0,0).value-before<3) return 127;
    wait=wait_for((uint32_t)child.value,0x80000100U);
    if(wait.pid!=child.value || wait.status!=7 || wait.ticks<=0x80000000U || wait.ticks>=0x80000100U) return 128;
    child=fork_program_paths("probe","sig-wait",3);
    sig_reset(); wait=wait_for((uint32_t)child.value,100);
    if(wait.pid || wait.status || !wait.ticks || wait.ticks>=100 || sig_count!=1 || sig_seen[0]!=1004) return 129;
    wait=wait_for((uint32_t)child.value,0);
    if(wait.pid!=child.value || wait.status!=8) return 130;
    child=fork_program_paths("probe","sig-victim",3);
    if(child.value<0 || call(Q9A_SEND,(uint64_t)child.value,1006).value) return 131;
    wait=wait_for((uint32_t)child.value,0);
    if(wait.pid!=child.value || wait.status!=1006) return 132;
    child=fork_program_paths("probe","sig-mask-kill",3);
    call(Q9A_SLEEP,3,0);
    if(child.value<0 || call(Q9A_SEND,(uint64_t)child.value,Q9A_S_KILL).value) return 133;
    wait=wait_for((uint32_t)child.value,0);
    if(wait.pid!=child.value || wait.status!=Q9A_S_KILL) return 134;
    sig_reset(); child=fork_program_paths("probe","sig-read",3);
    char line[16]; struct result read=call3(Q9A_I_READLN,0,(uintptr_t)line,sizeof(line));
    if(read.value!=-233 || read.extra!=26 || sig_count!=2 || sig_seen[0]!=1005 || sig_seen[1]!=26) return 135;
    wait=wait_for((uint32_t)child.value,0);
    if(wait.pid!=child.value || wait.status) return 136;
    sig_mode=6; sig_reset(); child=fork_program_paths("probe","sig-read",3);
    read=call3(Q9A_I_READLN,0,(uintptr_t)line,sizeof(line));
    if (read.value!=-233 || sig_count!=2 || sig_error) return 151;
    if (wait_for((uint32_t)child.value,0).status) return 152;
    sig_mode=5; sig_reset(); child=fork_program_paths("probe","sig-read",3);
    read=call3(Q9A_I_READLN,0,(uintptr_t)line,sizeof(line));
    if (read.value!=-233 || sig_count!=2 || sig_peak!=2 || sig_seen[0]!=1005 || sig_seen[1]!=26) return 148;
    if (wait_for((uint32_t)child.value,0).status) return 149;
    sig_mode=0; sig_reset(); child=fork_program_paths("probe","sig-read",3);
    if (call(Q9A_SIGMASK,1,0).value) return 137;
    read=call3(Q9A_I_READLN,0,(uintptr_t)line,sizeof(line));
    if (read.value!=-233 || sig_count || call(Q9A_SIGMASK,0,0).value || sig_count!=2 || sig_seen[0]!=1005 || sig_seen[1]!=26) return 138;
    if (wait_for((uint32_t)child.value,0).status) return 139;
    sig_reset(); child=fork_program_paths("probe","sig-wait",3);
    slept=call(Q9A_SLEEP,0,0);
    if (slept.value || slept.extra!=1004 || sig_count!=1 || sig_seen[0]!=1004) return 140;
    if (wait_for((uint32_t)child.value,0).status!=8) return 141;
    child=fork_program_paths("probe","sig-self-kill",3);
    wait=wait_for((uint32_t)child.value,0);
    if (wait.pid!=child.value || wait.status!=Q9A_S_KILL) return 142;
    sig_reset(); child=fork_program_paths("probe","sig-delay",3);
    call(Q9A_SIGMASK,1,0); call(Q9A_SEND,sig_self,1007);
    wait=wait_for((uint32_t)child.value,0);
    if (wait.pid || sig_count!=1 || sig_seen[0]!=1007) return 143;
    if (wait_for((uint32_t)child.value,0).status!=7) return 144;
    if(intercept(0).value) return 145;
    put("signal and wait PASS\r\n"); return 0;
}
