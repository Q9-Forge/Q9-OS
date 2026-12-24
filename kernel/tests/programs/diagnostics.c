/* Each build produces one independent, reentrant command module. */
#include <programs/user.h>
#include "native_cpu.h"
#include "../../../include/q9help.h"
#if Q9A_COMMAND == 9 || Q9A_COMMAND == 12
#include "probe_cpu.h"
#endif

#if Q9A_COMMAND == 12
#include "signal_tests.h"
#include "loader_tests.h"
static volatile uint64_t initialized_counter=UINT64_C(0x1122334455667788);
static volatile uint64_t zero_counter, large_bss[1024];
static const char pointer_text[]="shared text";
static int pointer_function(int value) { return value+7; }
static volatile uint64_t * volatile data_pointer=&zero_counter;
static volatile uint64_t * volatile interior_pointer=&large_bss[999];
static const char * volatile code_text_pointer=pointer_text;
static int (* volatile code_function_pointer)(int)=pointer_function;
static int fresh_data(void)
{
    return initialized_counter==UINT64_C(0x1122334455667788) && !zero_counter && !large_bss[999] &&
        data_pointer==&zero_counter && interior_pointer==&large_bss[999] &&
        code_text_pointer==pointer_text && code_function_pointer==pointer_function && code_function_pointer(5)==12;
}
static uint32_t module_hash(const unsigned char *m)
{
    uint32_t size=(uint32_t)m[4]|(uint32_t)m[5]<<8|(uint32_t)m[6]<<16|(uint32_t)m[7]<<24, hash=2166136261U;
    for(uint32_t i=0;i<size;i++) hash=(hash^m[i])*16777619U;
    return hash;
}
#include "process_tests.h"
#include "memory_tests.h"
#include "scheduler_tests.h"
#include "file_creation_tests.h"
#include "time_tests.h"
#endif
int q9a_program(const char *args, const struct q9a_fork_params *startup)
{
    (void)startup;
#if Q9A_COMMAND == 9
    if (startup && q9_help_requested(args, startup->param_size)) {
        put("Usage: fault\rPurpose: Trigger a diagnostic fault.\r");
        return 0;
    }
    probe_fault();
#elif Q9A_COMMAND == 12
    if (startup && q9_help_requested(args, startup->param_size)) {
        put("Usage: probe\rPurpose: Run system diagnostics.\r");
        return 0;
    }
    if (!startup || startup->reserved || !startup->proc_id || startup->params!=(uintptr_t)args ||
        startup->mem_end<(uintptr_t)startup+sizeof(*startup) || startup->mem_size<16384 ||
        !startup->mod_head || *(const uint16_t *)(uintptr_t)startup->mod_head!=Q9A_MODULE_SYNC) return 50;
    if (!fresh_data()) return 75;
    /* When selected as the initial test program there is no sysgo. */
    if (startup->proc_id == 1) {
        if (call(Q9A_I_OPEN,(uintptr_t)"/term",3).value != 0 ||
            call(Q9A_I_DUP,0,0).value != 1 || call(Q9A_I_DUP,0,0).value != 2) return 76;
        if (equal(args,"/dd")) { put(args); put("\r\n"); return 0; }
    }
    if (equal(args,"module-growth")) return loader_growth();
    if (equal(args,"sticky-unlink")) return sticky_unlink();
    if (equal(args,"sticky-pressure")) return sticky_pressure();
    if (equal(args,"time") || equal(args,"time-no-rtc") || equal(args,"time-unstarted")) return time_test(args);
    if (args[0]=='t' && args[1]=='s' && args[2]==' ')
        return time_set(args+3);
    if (equal(args,"deldir-open")) {
        struct result file=call(Q9A_I_OPEN,(uintptr_t)"/dd/open-tree/protected",1);
        if (file.value<0) return 251;
        put("deldir open ready\r\n"); call(Q9A_SLEEP,0,0); return 0;
    }
    if (equal(args,"file-creation")) return file_creation_test();
    if (equal(args,"scheduler-config")) return scheduler_config_test(startup);
    if (equal(args,"scheduler")) return scheduler_test(startup);
    if (args[0]=='s' && args[1]=='c' && args[2]=='h' && args[3]=='e' && args[4]=='d' && args[5]=='-') return scheduler_child(args,startup);
    if (equal(args,"memory")) return memory_test(startup);
    if (equal(args,"memory-console")) return memory_console_test(startup);
    if (args[0]=='h' && args[1]=='e' && args[2]=='a' && args[3]=='p' && args[4]=='-') return memory_child(args,startup);
    if (equal(args,"process")) return process_test(startup);
    if (args[0]=='p' && args[1]=='r' && args[2]=='o' && args[3]=='c' && args[4]=='-') return process_child(args,startup);
    if (equal(args,"loader")) return loader_test(startup);
    if (args[0]=='l' && args[1]=='i' && args[2]=='n' && args[3]=='k' && args[4]=='s' && args[5]=='-') return loader_lifetime(args);
    if (equal(args,"loader-leak")) return loader_leak();
    if (equal(args,"signals")) return signal_test(startup);
    if (equal(args,"signal-console")) return signal_console_test(startup);
    if (args[0]=='s' && args[1]=='i' && args[2]=='g' && args[3]=='-') return signal_child(args,startup);
    if (args[0]=='@') {
        uint64_t code=0,data=0;
        if(startup->param_size!=17) return 76;
        for(unsigned int i=0;i<8;i++) { code|=(uint64_t)(unsigned char)args[1+i]<<(8*i);data|=(uint64_t)(unsigned char)args[9+i]<<(8*i); }
        return startup->mod_head!=code || (uintptr_t)&initialized_counter==data ? 77:0;
    }
    if (equal(args,"fork-none") || equal(args,"fork-inherit")) {
        unsigned int expected=equal(args,"fork-inherit")?200:128;
        return startup->priority!=expected || startup->path_count || startup->owner ||
            call(Q9A_I_CLOSE,0,0).value!=-201 || call(Q9A_I_CLOSE,1,0).value!=-201 ? 51:0;
    }
    if (args[0]=='*') {
        if (startup->param_size!=5 || args[1] || args[2]!='B' || args[3]!='\r' || (unsigned char)args[4]!=255 || args[5] ||
            startup->priority!=200 || startup->path_count!=1 || startup->mem_size<49152 ||
            call(Q9A_I_CLOSE,0,0).value || call(Q9A_I_CLOSE,1,0).value!=-201) return 52;
        struct q9a_process own;
        unsigned int i=0;
        do { if (call(Q9A_PROCESS,i++,(uintptr_t)&own).value) return 53; } while (own.pid!=startup->proc_id);
        if (own.priority!=200 || own.owner!=startup->owner || own.memory!=startup->mem_size) return 54;
        struct result inherited=fork_program_paths("probe","fork-inherit",0);
        if (inherited.value<0) return 55;
        struct result done=call(Q9A_WAIT,(uint64_t)inherited.value,0);
        return done.value!=inherited.value || done.extra ? 56:0;
    }
    if (args[0]=='$') return startup->param_size!=Q9A_MAX_PARAMS || args[Q9A_MAX_PARAMS-1]!='y' || args[Q9A_MAX_PARAMS] ? 57:0;
    if (equal(args, "sleep-witness")) return 0;
    if (equal(args, "init-limits") || equal(args,"init-fixed-limits")) {
        struct result a = fork_program("sleep", "0");
        struct result b = fork_program("sleep", "0");
        struct result c = fork_program("sleep", "0");
        if (a.value <= 0 || b.value <= 0 || (equal(args,"init-fixed-limits")?c.value!=-229:c.value<=0)) return 40;
        /* The three standard descriptors share one of four system paths. */
        for (int fd = 3; fd <= 5; ++fd)
            if (call(Q9A_I_OPEN, (uintptr_t)"/term", 1).value != fd) return 41;
        if (call(Q9A_I_OPEN, (uintptr_t)"/term", 1).value != -200) return 41;
        for (int fd = 3; fd <= 5; ++fd)
            if (call(Q9A_I_CLOSE, fd, 0).value) return 41;
        if (call(Q9A_SEND, (uint64_t)a.value, Q9A_S_KILL).value || call(Q9A_SEND, (uint64_t)b.value, Q9A_S_KILL).value ||
            call(Q9A_WAIT, (uint64_t)a.value, 0).value != a.value || call(Q9A_WAIT, (uint64_t)b.value, 0).value != b.value ||
            (c.value>0 && (call(Q9A_SEND,(uint64_t)c.value,Q9A_S_KILL).value || call(Q9A_WAIT,(uint64_t)c.value,0).value!=c.value))) return 42;
        struct result spinning = fork_program("spin", "");
        if (spinning.value <= 0) return 43;
        uint64_t began = (uint64_t)call(Q9A_TICKS, 0, 0).value;
        if (call(Q9A_SLEEP, 50, 0).value) return 44;
        uint64_t elapsed = (uint64_t)call(Q9A_TICKS, 0, 0).value - began;
        struct q9a_process info; unsigned int index = 0;
        do { if (call(Q9A_PROCESS, index++, (uintptr_t)&info).value) return 45; } while (info.pid != spinning.value);
        if (!info.preemptions || info.preemptions >= elapsed / 2) return 46;
        if (call(Q9A_SEND, (uint64_t)spinning.value, Q9A_S_KILL).value ||
            call(Q9A_WAIT, (uint64_t)spinning.value, 0).value != spinning.value) return 47;
        put("Init limits and time-slice checks passed.\r\n");
        call(Q9A_POWER, 0, 0); return 0;
    }
    {
    uint32_t unchanged=module_hash((const unsigned char *)(uintptr_t)startup->mod_head);
    initialized_counter=99;zero_counter=77;large_bss[999]=55;
    unsigned char shared_payload[17];shared_payload[0]='@';
    for(unsigned int i=0;i<8;i++) {
        shared_payload[1+i]=(unsigned char)(startup->mod_head>>(8*i));
        shared_payload[9+i]=(unsigned char)((uintptr_t)&initialized_counter>>(8*i));
    }
    struct q9a_fork_request isolated={.mod_name=(uintptr_t)"probe",.params=(uintptr_t)shared_payload,.param_size=17};
    struct result separate=call(Q9A_FORK,(uintptr_t)&isolated,0);
    if(separate.value<0) return 78;
    struct result isolated_status=call(Q9A_WAIT,(uint64_t)separate.value,0);
    if(isolated_status.value!=separate.value || isolated_status.extra || initialized_counter!=99 || zero_counter!=77 ||
        large_bss[999]!=55 || module_hash((const unsigned char *)(uintptr_t)startup->mod_head)!=unchanged ||
        call(Q9A_MEMORY,startup->mod_head,0).value!=-1) return 79;
    /* Zombies retain their PIDs. Collection returns the slot and PID to use. */
    struct result held=fork_program_paths("sleep","0",0);
    if(held.value<0 || call(Q9A_SEND, (uint64_t)held.value, Q9A_S_KILL).value) return 80;
    struct result live=fork_program_paths("sleep","0",0);
    if(live.value<0 || live.value==held.value || call(Q9A_WAIT,(uint64_t)held.value,0).value!=held.value) return 81;
    struct result reused=fork_program_paths("sleep","0",0);
    if(reused.value!=held.value || reused.value==live.value || call(Q9A_SEND, (uint64_t)live.value, Q9A_S_KILL).value ||
        call(Q9A_SEND, (uint64_t)reused.value, Q9A_S_KILL).value || call(Q9A_WAIT,(uint64_t)live.value,0).value!=live.value ||
        call(Q9A_WAIT,(uint64_t)reused.value,0).value!=reused.value) return 82;
    struct q9a_memory fork_before,fork_after;
    if (call(Q9A_MEMORY,(uintptr_t)&fork_before,0).value) return 58;
    unsigned char payload[Q9A_MAX_PARAMS];
    payload[0]='*';payload[1]=0;payload[2]='B';payload[3]='\r';payload[4]=255;
    struct q9a_fork_request request={.mod_name=(uintptr_t)"probe",.params=(uintptr_t)payload,
        .mem_size=32768,.param_size=5,.priority=200,.path_count=1,.type_lang=0x101};
    struct result structured=call(Q9A_FORK,(uintptr_t)&request,0);
    if (structured.value<0) return 59;
    /* A newly ready higher-priority child runs before this lower-priority caller. */
    struct result complete=call(Q9A_WAIT,(uint64_t)structured.value,Q9A_WAIT_NOHANG);
    if (complete.value!=structured.value || complete.extra) return 60;
    request=(struct q9a_fork_request){.mod_name=(uintptr_t)"probe",.params=(uintptr_t)"fork-none",.param_size=9};
    structured=call(Q9A_FORK,(uintptr_t)&request,0);
    if (structured.value<0) return 61;
    complete=call(Q9A_WAIT,(uint64_t)structured.value,0);
    if (complete.value!=structured.value || complete.extra) return 62;
    payload[0]='$';payload[Q9A_MAX_PARAMS-1]='y';
    request.params=(uintptr_t)payload;request.param_size=Q9A_MAX_PARAMS;request.mem_size=32768;
    structured=call(Q9A_FORK,(uintptr_t)&request,0);
    if (structured.value<0) return 63;
    complete=call(Q9A_WAIT,(uint64_t)structured.value,0);
    if (complete.value!=structured.value || complete.extra) return 64;
    request.mem_size=Q9A_MAX_EXTRA_MEMORY;
    structured=call(Q9A_FORK,(uintptr_t)&request,0);
    if(structured.value<0) {
        if(structured.value!=-207 || fork_before.largest>Q9A_MAX_EXTRA_MEMORY+65536U) return 74;
    } else {
        complete=call(Q9A_WAIT,(uint64_t)structured.value,0);
        if(complete.value!=structured.value || complete.extra) return 74;
    }
    request=(struct q9a_fork_request){.mod_name=(uintptr_t)"version"};
    if (call(Q9A_FORK,0,0).value!=-225 || call(Q9A_FORK,(uintptr_t)&request,1).value!=-225) return 65;
    request.path_count=33;
    if (call(Q9A_FORK,(uintptr_t)&request,0).value!=-225) return 66;
    request.path_count=0;request.param_size=Q9A_MAX_PARAMS+1;
    if (call(Q9A_FORK,(uintptr_t)&request,0).value!=-225) return 67;
    request.param_size=1;
    if (call(Q9A_FORK,(uintptr_t)&request,0).value!=-225) return 68;
    request.param_size=0;request.mem_size=Q9A_MAX_EXTRA_MEMORY+1;
    if (call(Q9A_FORK,(uintptr_t)&request,0).value!=-225) return 69;
    request.mem_size=0;request.orphan=1;
    if (call(Q9A_FORK,(uintptr_t)&request,0).value!=-225) return 70;
    request.orphan=0;request.type_lang=0x201;
    if (call(Q9A_FORK,(uintptr_t)&request,0).value!=-225) return 71;
    request.type_lang=0;
    structured=call(Q9A_FORK,(uintptr_t)&request,0); /* zero-size, null parameter buffer */
    if (structured.value<0) return 72;
    complete=call(Q9A_WAIT,(uint64_t)structured.value,0);
    if (complete.value!=structured.value || complete.extra ||
        call(Q9A_MEMORY,(uintptr_t)&fork_after,0).value || fork_after.free!=fork_before.free) return 73;
    }
    /* Invalid user pointers and unknown services must return errors, not trap. */
    if (call(Q9A_WRITE, 0, 8).value != -1 || call(0xffff, 0, 0).value != -1 ||
        call(Q9A_MEMORY, 1, 0).value != -1) return 1;
    unsigned char bytes[16];
    struct q9a_module_read request = {0, 0, sizeof(bytes), (uintptr_t)bytes};
    if (call(Q9A_MODULE_READ, 0, 0).value != -1 ||
        call(Q9A_MODULE_READ, (uintptr_t)&request, 0).value) return 4;
    request.offset = UINT64_MAX;
    if (call(Q9A_MODULE_READ, (uintptr_t)&request, 0).value != -1) return 5;
    request.offset = 0; request.buffer = 0;
    if (call(Q9A_MODULE_READ, (uintptr_t)&request, 0).value != -1) return 6;
    request.buffer = (uintptr_t)bytes; request.index = UINT64_MAX;
    if (call(Q9A_MODULE_READ, (uintptr_t)&request, 0).value != -1) return 7;
    if (call(Q9A_WAIT, 0, Q9A_WAIT_NOHANG).value != -226 ||
        call(Q9A_WAIT, 0, UINT64_MAX).value != -225 ||
        call(Q9A_WAIT, UINT64_MAX, Q9A_WAIT_NOHANG).value != -225 ||
        call(Q9A_WAIT, 1, Q9A_WAIT_NOHANG).value != -226 ||
        call(Q9A_READ, 2, 0).value != -1) return 8;
    if (call(Q9A_SLEEP, UINT64_MAX, 0).value != -1) return 15;
    struct result witness = fork_program("probe", "sleep-witness");
    if (witness.value <= 0 || call(Q9A_SLEEP, 1, 0).value) return 20;
    struct result witnessed = call(Q9A_WAIT, (uint64_t)witness.value, Q9A_WAIT_NOHANG);
    if (witnessed.value != witness.value || witnessed.extra) return 21;
    /* Repeated one-tick requests must yield, rather than wait for 64 timer IRQs. */
    uint64_t began = (uint64_t)call(Q9A_TICKS, 0, 0).value;
    for (unsigned int i = 0; i < 64; i++) {
        struct result yielded = call(Q9A_SLEEP, 1, 0);
        if (yielded.value || yielded.extra) return 16;
    }
    if ((uint64_t)call(Q9A_TICKS, 0, 0).value - began >= 32) return 17;
    began = (uint64_t)call(Q9A_TICKS, 0, 0).value;
    if (call(Q9A_SLEEP, 4, 0).value ||
        (uint64_t)call(Q9A_TICKS, 0, 0).value - began < 3) return 18;
    began = (uint64_t)call(Q9A_TICKS, 0, 0).value;
    if (call(Q9A_SLEEP, 0x80000040U, 0).value ||
        (uint64_t)call(Q9A_TICKS, 0, 0).value - began < 24) return 19;
    struct q9a_memory before, during, after;
    if (call(Q9A_MEMORY, (uintptr_t)&before, 0).value) return 12;
    struct result sleeping = fork_program("sleep", "0");
    if (sleeping.value <= 0 || call(Q9A_WAIT, (uint64_t)sleeping.value, Q9A_WAIT_NOHANG).value != 0) return 9;
    if (call(Q9A_MEMORY, (uintptr_t)&during, 0).value || during.free >= before.free) return 13;
    if (call(Q9A_SEND, (uint64_t)sleeping.value, Q9A_S_KILL).value ||
        call(Q9A_READ, Q9A_READ_NOTIFY_CHILD, 0).value != Q9A_READ_CHILD) return 10;
    /* Private memory is reclaimed at exit; the zombie descriptor survives wait. */
    if (call(Q9A_MEMORY, (uintptr_t)&after, 0).value || after.free<=during.free || after.free>=before.free) return 14;
    struct result polled = call(Q9A_WAIT, (uint64_t)sleeping.value, Q9A_WAIT_NOHANG);
    if (polled.value != sleeping.value || polled.extra != Q9A_S_KILL ||
        call(Q9A_WAIT, (uint64_t)sleeping.value, Q9A_WAIT_NOHANG).value != -226 ||
        call(Q9A_MEMORY,(uintptr_t)&after,0).value || after.free!=before.free) return 11;
    struct result child = fork_program("echo", "nested child");
    if (child.value < 0) return 2;
    struct result waited = call(Q9A_WAIT, (uint64_t)child.value, 0);
    if (waited.value != child.value || waited.extra) return 3;
    put(Q9A_RUNTIME_ARCH " service and nested fork/wait checks passed.\r\n");
#endif
    return 0;
}
