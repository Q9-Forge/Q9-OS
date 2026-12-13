/* Exercise debugger ownership, input validation, signals and owner death. */
#include "../../../../../lib/q9rt/native/programs/user.h"
#include "../../../../native/debug_abi.h"
static int64_t debug(struct q9a_debug_request *r)
{ return call(Q9A_DEBUG,(uintptr_t)r,sizeof(*r)).value; }
static int wait_stop(unsigned pid,struct q9a_debug_status *s)
{
    struct q9a_debug_request r={Q9DBG_STATUS,pid,0,(uintptr_t)s,sizeof(*s),0};
    for(unsigned i=0;i<100;i++) {
        if(debug(&r)) return 1;
        if(s->stopped) return 0;
        if(s->state==Q9A_ZOMBIE) return 1;
        (void)call(Q9A_SLEEP,2,0);
    }
    return 1;
}
int q9a_program(const char *parameters,const struct q9a_fork_params *startup)
{
    struct q9a_debug_request r={.operation=Q9DBG_SPAWN,.address=(uintptr_t)"debugloop"};
    int64_t pid=debug(&r);
    if(pid<=0) return 1;
    if(equal(parameters,"abandon")) return 0; /* kernel must kill this debug child */
    struct q9a_debug_status status;
    r=(struct q9a_debug_request){Q9DBG_STATUS,(uint32_t)pid,0,(uintptr_t)&status,sizeof(status),0};
    if(debug(&r) || !status.stopped || status.reason!=Q9DBG_ENTRY) return 2;
    unsigned char byte=0;
    r=(struct q9a_debug_request){Q9DBG_READ,(uint32_t)pid,0x40200000,(uintptr_t)&byte,1,0};
    if(debug(&r)!=-225) return 3;
    r.address=status.image;r.buffer=0;
    if(debug(&r)!=-225) return 4;
    r.buffer=(uintptr_t)&byte;r.length=4097;
    if(debug(&r)!=-225) return 5;
    r.length=1;r.operation=Q9DBG_WRITE;
    if(debug(&r)!=-225) return 6;
    r=(struct q9a_debug_request){Q9DBG_REGISTER,(uint32_t)pid,33,0,0,0};
    if(debug(&r)!=-225) return 7;
    r.address=31;r.value=status.stack+1;
    if(debug(&r)!=-225) return 8;
    r.address=32;r.value=0x40200000;
    if(debug(&r)!=-225) return 9;
    r=(struct q9a_debug_request){Q9DBG_BREAK,(uint32_t)pid,status.data,0,0,0};
    if(debug(&r)!=-225) return 10;
    r=(struct q9a_debug_request){Q9DBG_STATUS,startup->proc_id,0,(uintptr_t)&status,sizeof(status),0};
    if(debug(&r)!=-224 || call(Q9A_DEBUG,0,sizeof(r)).value!=-225) return 11;
    r=(struct q9a_debug_request){.operation=Q9DBG_STEP,.pid=(unsigned)pid};
    if(debug(&r) || wait_stop((unsigned)pid,&status) || status.reason!=Q9DBG_STEPPED) return 22;
    r.operation=Q9DBG_BREAK;r.address=status.registers.pc+4;
    if(debug(&r)) return 23;
    r.operation=Q9DBG_CONTINUE;
    if(debug(&r) || wait_stop((unsigned)pid,&status) || status.reason!=Q9DBG_BREAKPOINT) return 24;
    /* The exact same image executes normally in another process. */
    struct result peer=fork_program_paths("debugloop","",0);
    if(peer.value<=0) return 25;
    struct result peer_done=call(Q9A_WAIT,(uint64_t)peer.value,0);
    if(peer_done.value!=peer.value || peer_done.extra!=7) return 26;
    r=(struct q9a_debug_request){Q9DBG_STATUS,startup->proc_id,0,(uintptr_t)&status,sizeof(status),0};
    struct result sibling=fork_program_paths("sleep","0",0);
    if(sibling.value<=0) return 12;
    r.pid=(uint32_t)sibling.value;
    if(debug(&r)!=-224) return 13;
    if(call(Q9A_SEND,(uint64_t)sibling.value,Q9A_S_KILL).value ||
       call(Q9A_WAIT,(uint64_t)sibling.value,0).value!=sibling.value) return 14;
    /* Ordinary signals queue while stopped; only the debug service resumes it. */
    if(call(Q9A_SEND,(uint64_t)pid,Q9A_S_INT).value) return 15;
    r.pid=(uint32_t)pid;
    if(debug(&r) || !status.stopped) return 16;
    r=(struct q9a_debug_request){.operation=Q9DBG_CONTINUE,.pid=(uint32_t)pid};
    if(debug(&r)) return 17;
    struct result done=call(Q9A_WAIT,(uint64_t)pid,0);
    if(done.value!=pid || done.extra!=Q9A_S_INT) return 18;
    /* A child that exits while its waiting parent is paused is still reaped. */
    r=(struct q9a_debug_request){.operation=Q9DBG_SPAWN,.address=(uintptr_t)"debugloop",.buffer=(uintptr_t)"wait",.length=4};
    pid=debug(&r);if(pid<=0) return 27;
    r=(struct q9a_debug_request){.operation=Q9DBG_CONTINUE,.pid=(unsigned)pid};
    if(debug(&r)) return 28;
    for(unsigned i=0;;i++) {
        r=(struct q9a_debug_request){Q9DBG_STATUS,(unsigned)pid,0,(uintptr_t)&status,sizeof(status),0};
        if(debug(&r) || i==100) return 29;
        if(status.state==Q9A_WAITING) break;
        (void)call(Q9A_SLEEP,2,0);
    }
    r.operation=Q9DBG_PAUSE;if(debug(&r)) return 30;
    (void)call(Q9A_SLEEP,70,0);
    r.operation=Q9DBG_CONTINUE;if(debug(&r)) return 31;
    done=call(Q9A_WAIT,(uint64_t)pid,0);
    if(done.value!=pid || done.extra!=7) return 32;
    struct result owner=fork_program_paths("debugguard","abandon",0);
    if(owner.value<=0) return 19;
    done=call(Q9A_WAIT,(uint64_t)owner.value,0);
    if(done.value!=owner.value || done.extra) return 20;
    for(unsigned i=0;;i++) {
        struct q9a_process p;
        if(call(Q9A_PROCESS,i,(uintptr_t)&p).value) break;
        if(equal(p.name,"debugloop")) return 21;
    }
    put("debug guard PASS\r\n");return 0;
}
