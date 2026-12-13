/* Real EL0 PIPEMAN regression fixture; installed only by Q9A_PIPE_TEST. */
#include "../../../../../lib/q9rt/native/programs/user.h"
static volatile uint32_t seen;
static volatile uintptr_t heap_read,heap_reused;
static void signal_handler(uint32_t code,uint32_t pending)
{
    (void)pending;seen=code;
    if(heap_read && code==201) {
        uintptr_t old=heap_read;heap_read=0;
        if(return_memory((void *)old,32).value) { seen=999;return; }
        put("pipecheck 7\r\n");
    struct result block=request_memory(32,0);heap_reused=(uintptr_t)block.value;
        if(block.value<=0) { seen=999;return; }
        for(unsigned i=0;i<32;i++) ((volatile unsigned char *)heap_reused)[i]=0x5a;
    }
}
static int write_bytes(unsigned path,const void *buffer,unsigned count)
{ return (int)call3(Q9A_I_WRITE,path,(uintptr_t)buffer,count).value; }
static int close_path(unsigned path) { return (int)call(Q9A_I_CLOSE,path,0).value; }
static int wait_child(struct result child,unsigned status)
{ if(child.value<=0) return 0;struct wait_result r=wait_for((uint32_t)child.value,0);return r.pid==child.value && r.status==status; }
static uint32_t parent_pid(uint32_t id)
{ struct q9a_process p;for(unsigned i=0;!call(Q9A_PROCESS,i,(uintptr_t)&p).value;i++) if(p.pid==id) return p.parent;return 0; }
int q9a_program(const char *args,const struct q9a_fork_params *startup)
{
    unsigned char buffer[4096];
    if(equal(args,"writer")) {
        call(Q9A_SLEEP,3,0);if(write_bytes(3,"line",4)!=4) return 70;
        call(Q9A_SLEEP,3,0);return write_bytes(3,"\r",1)==1?0:71;
    }
    if(equal(args,"notifier")) { call(Q9A_SLEEP,3,0);return write_bytes(3,"N",1)==1?0:72; }
    if(equal(args,"holder")) { call(Q9A_SLEEP,0,0);return 73; }
    if(equal(args,"interrupt")) {
        call(Q9A_SLEEP,8,0);return call(Q9A_SEND,parent_pid(startup->proc_id),Q9A_S_INT).value?74:0;
    }
    if(equal(args,"heap-writer")) {
        if(write_bytes(3,"head",4)!=4) return 75;
        call(Q9A_SLEEP,4,0);
        if(call(Q9A_SEND,parent_pid(startup->proc_id),201).value) return 76;
        call(Q9A_SLEEP,8,0);return write_bytes(3,"\r",1)==1?0:77;
    }
    if(equal(args,"drain")) {
        uint32_t total=0;
        for(;;) {
            int64_t n=call3(Q9A_I_READ,3,(uintptr_t)buffer,sizeof(buffer)).value;
            if(n==-211) break;if(n<=0) return 78;
            for(int64_t i=0;i<n;i++) if(buffer[i]!=(unsigned char)((total+(uint32_t)i)&255)) return 79;
            total+=(uint32_t)n;
        }
        return total==32768?0:80;
    }
    put("pipecheck start\r\n");
    int64_t path=call(Q9A_I_OPEN,(uintptr_t)"/pipe",3).value;
    if(path!=3 || call(Q9A_I_GETSTT,3,Q9A_SS_SIZE).value!=1024 || call(Q9A_I_GETSTT,3,Q9A_SS_READY).value!=-246) return 1;
    if(call(Q9A_I_DUP,3,0).value!=4 || write_bytes(4,"abc\0",4)!=4 || call(Q9A_I_GETSTT,3,Q9A_SS_READY).value!=4) return 2;
    if(call3(Q9A_I_READ,3,(uintptr_t)buffer,4).value!=4 || buffer[0]!='a' || buffer[3]) return 3;
    if(close_path(4) || call3(Q9A_I_READ,3,(uintptr_t)buffer,1).value!=-211 || close_path(3)) return 4;
    put("pipecheck 1\r\n");
    path=call(Q9A_I_OPEN,(uintptr_t)"/pipe/CaseName",2).value;
    if(path!=3 || write_bytes(3,"saved",5)!=5 || close_path(3)) return 5;
    path=call(Q9A_I_OPEN,(uintptr_t)"/pipe/casename",1).value;
    if(path!=3 || write_bytes(3,"bad",3)!=-203 || call3(Q9A_I_READ,3,(uintptr_t)buffer,32).value!=5) return 6;
    if(call3(Q9A_I_READ,3,(uintptr_t)buffer,32).value!=-211 || close_path(3) || call(Q9A_I_DELETE,(uintptr_t)"/pipe/casename",0).value!=-216) return 7;
    if(call(Q9A_I_OPEN,(uintptr_t)"/pipe",3).value!=3) return 8;
    put("pipecheck 2\r\n");
    struct result child=fork_program_paths("pipecheck","writer",4);
    if(call3(Q9A_I_READLN,3,(uintptr_t)buffer,32).value!=5 || buffer[4]!='\r' || !wait_child(child,0) || close_path(3)) return 9;
    if(call(Q9A_I_OPEN,(uintptr_t)"/pipe",3).value!=3) return 10;
    put("pipecheck 3\r\n");
    child=fork_program_paths("pipecheck","drain",4);
    for(unsigned i=0;i<sizeof(buffer);i++) buffer[i]=(unsigned char)i;
    for(unsigned i=0;i<8;i++) if(write_bytes(3,buffer,sizeof(buffer))!=(int)sizeof(buffer)) return 11;
    if(close_path(3) || !wait_child(child,0)) return 12;
    if(call(Q9A_I_OPEN,(uintptr_t)"/pipe",3).value!=3 || write_bytes(3,buffer,sizeof(buffer))!=-245 || close_path(3)) return 13;
    put("pipecheck 4\r\n");
    if(intercept(signal_handler).value) return 14;
    if(call(Q9A_I_OPEN,(uintptr_t)"/pipe",3).value!=3 || call3(Q9A_I_SETSTT,3,Q9A_SS_SSIG,201).value) return 15;
    put("pipecheck 5\r\n");
    seen=0;child=fork_program_paths("pipecheck","notifier",4);call(Q9A_SLEEP,30,0);
    if(!wait_child(child,0) || seen!=201 || call3(Q9A_I_READ,3,(uintptr_t)buffer,1).value!=1) return 16;
    seen=0;
    if(call3(Q9A_I_SETSTT,3,Q9A_SS_SSIG,202).value || call(Q9A_I_SETSTT,3,Q9A_SS_RELEA).value) return 17;
    child=fork_program_paths("pipecheck","notifier",4);call(Q9A_SLEEP,10,0);
    if(!wait_child(child,0) || seen || close_path(3)) return 18;
    if(call(Q9A_I_OPEN,(uintptr_t)"/pipe",3).value!=3) return 19;
    put("pipecheck 6\r\n");
    child=fork_program_paths("pipecheck","holder",4);
    struct result sender=fork_program_paths("pipecheck","interrupt",3);
    if(write_bytes(3,buffer,sizeof(buffer))!=-233 || seen!=Q9A_S_INT) return 20;
    call(Q9A_SEND,(uint64_t)child.value,Q9A_S_KILL);
    if(!wait_child(child,Q9A_S_KILL) || !wait_child(sender,0) || close_path(3)) return 21;
    if(call(Q9A_I_OPEN,(uintptr_t)"/pipe",3).value!=3) return 22;
    struct result block=request_memory(32,0);if(block.value<=0) return 23;
    heap_read=(uintptr_t)block.value;heap_reused=0;
    child=fork_program_paths("pipecheck","heap-writer",4);
    if(call3(Q9A_I_READLN,3,(uintptr_t)heap_read,32).value!=-210 || !heap_reused || seen!=201) return 24;
    if(!wait_child(child,0)) return 25;
    for(unsigned i=0;i<32;i++) if(((volatile unsigned char *)heap_reused)[i]!=0x5a) return 26;
    if(return_memory((void *)heap_reused,32).value || close_path(3) || intercept(0).value) return 27;
    if(call(Q9A_I_OPEN,(uintptr_t)"/pipe/blocked",3).value!=3 || call(Q9A_I_DELETE,(uintptr_t)"/pipe/blocked",0).value!=-250 || close_path(3)) return 28;
    put("PIPEMAN native paths, status, dup/fork, blocking, EOF, write error, signals, cancellation and cleanup PASS\r\n");return 0;
}
