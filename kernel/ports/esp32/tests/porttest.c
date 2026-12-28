/* Exercise timer preemption through the existing Q9 process services. */
#include "q9help.h"
#include "q9rt.h"
#include "q9k_svcnum.h"
#include "q9k_config.h"

/* Q9 exception callbacks enter with a1 pointing at a four-word record:
 * old EPC, Xtensa EXCCAUSE, old a1, old a2. Resume manually, as an x86
 * callback edits its saved return address and restores its old stack. */
extern void strap_resume(void);
__asm__(".text\n"
        ".balign 4\n"
        ".global strap_resume\n"
        "strap_resume:\n"
        "l32i a0, a1, 4\n"
        "addi a0, a0, 2\n"       /* skip the 16-bit `ill.n` */
        "s32i a0, a1, 4\n"
        "l32i a3, a1, 12\n"
        "l32i a2, a1, 16\n"
        "mov a1, a3\n"
        "jx a0\n");

static int check_strap(void)
{
    uint32_t table[4]={6,(uintptr_t)strap_resume,0xffffffffU,0};
    uint32_t block[10]={Q9_SVC_STRAP|0x10000U,0,20,0,(uintptr_t)table};
    if(q9rt_syscall(block))return 6;
    __asm__ volatile("ill.n" ::: "memory");
    block[3]=0;
    table[1]=0;
    if(q9rt_syscall(block))return 6;
    q9_putln(Q9_PATH_STDOUT,"STRAP_RESUME_OK");
    return 0;
}
/* Touch allocated bytes, then re-read after all writes to detect aliases. */
static int check_directory(void)
{
    uint32_t nodes[48], b[10], bytes=sizeof(nodes);
    if(q9_gmoddr(nodes,&bytes)<0 || !bytes ||
       !q9_streq((const char *)(uintptr_t)nodes[0],"f0"))return 4;
    memset(b,0,sizeof(b));b[0]=Q9_SVC_GMODDR|0x20000U;b[2]=40;
    b[3]=(uintptr_t)nodes;b[4]=sizeof(nodes);
    if(q9rt_syscall(b) || !b[4] ||
       !q9_streq((const char *)(uintptr_t)nodes[0],"kernel"))return 4;
    q9_putln(Q9_PATH_STDOUT,"DIRECTORY_ORDER_OK");
    return 0;
}
static int check_memory(void)
{
    uint32_t pointers[24],sizes[24],count=0,total=0;
    Q9X_MemInfo before,after;
    if(q9_gblkmp(&before)<0)return 3;
    for(uint32_t request=16384;request>=256;request/=4) {
        while(count<24) {
            uint32_t b[10]={Q9_SVC_SRQMEM|0x10000U,0,40,0,request};
            if(q9rt_syscall(b))break;
            pointers[count]=b[3];sizes[count]=b[4];total+=b[4];
            volatile unsigned char *bytes=(void *)(uintptr_t)b[3];
            for(uint32_t i=0;i<b[4];i++)bytes[i]=(unsigned char)(i*37U+count*13U);
            count++;
        }
    }
    int failed=total<128U*1024U;
    for(uint32_t n=0;n<count;n++) {
        volatile unsigned char *bytes=(void *)(uintptr_t)pointers[n];
        for(uint32_t i=0;i<sizes[n];i++)
            if(bytes[i]!=(unsigned char)(i*37U+n*13U))failed=1;
    }
    for(uint32_t n=0;n<count;n++) {
        uint32_t b[10]={Q9_SVC_SRTMEM|0x10000U,0,40,pointers[n],sizes[n]};
        if(q9rt_syscall(b))failed=1;
    }
    if(q9_gblkmp(&after)<0 || before.free_bytes!=after.free_bytes)failed=1;
    if(failed)return 3;
    q9_putln(Q9_PATH_STDOUT,"RAM_BANKS_OK");
    return 0;
}
static int check_accounting(uint32_t pid)
{
    uint32_t desc[128],count=sizeof(desc),before,after;
    if(q9_gprdsc(pid,1,desc,&count)<0)return 5;
    before=desc[0xc0/4]; if(before<Q9X_CFG_KSTACK_SIZE+4096+256+512+1152)return 5;
    uint32_t b[10]={Q9_SVC_SRQMEM|0x10000U,0,40,0,1024};
    if(q9rt_syscall(b))return 5;
    uint32_t address=b[3],size=b[4]; count=sizeof(desc);
    if(q9_gprdsc(pid,1,desc,&count)<0)return 5;
    after=desc[0xc0/4];
    uint32_t release[10]={Q9_SVC_SRTMEM|0x10000U,0,40,address,size};
    if(q9rt_syscall(release) || after-before!=size)return 5;
    count=sizeof(desc);
    if(q9_gprdsc(pid,1,desc,&count)<0 || desc[0xc0/4]!=before)return 5;
    if(check_strap())return 6;
    q9_putln(Q9_PATH_STDOUT,"ACCOUNTING_SERVICES_OK");
    return 0;
}
static int directories(int remove)
{
    for(unsigned i=0;i<20;i++) {
        char name[]={'a','u','d','i','t',(char)('0'+i/10),(char)('0'+i%10),0};
        uint32_t b[10]={(remove?Q9_SVC_DELMDIR:Q9_SVC_MKMDIR)|0x10000U,0,40,(uintptr_t)name,0x777};
        if(q9rt_syscall(b))return 7;
    }
    return 0;
}
static int check_sysid(void)
{
    char ident[Q9X_SYSID_TEXT_MAX], copyright[Q9X_SYSID_TEXT_MAX];
    uint32_t b[14]={Q9_SVC_SYSID | 0x10000U, 0, sizeof(b)};
    b[Q9X_SYSID_IDENT/4]=(uintptr_t)ident;
    b[Q9X_SYSID_COPYRIGHT/4]=(uintptr_t)copyright;
    if(q9rt_syscall(b) || b[Q9X_SYSID_MPU/4]!=0x4C5836U) return 1;
    const char *prefix="Q9-OS/ESP32 kernel ";
    for(unsigned i=0;prefix[i];++i) if(ident[i]!=prefix[i])return 1;
    q9_putln(Q9_PATH_STDOUT,"SYSID_OK");
    return 0;
}
int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    if (fp && q9_help_requested(fp->params, fp->param_size)) {
        q9_putln(1, "Usage: porttest");
        return 0;
    }
    uint32_t status;
    int32_t child;
    (void)state;
    if (fp->param_size && fp->params[0] == 's')
        for (;;) __asm__ volatile("nop");
    if (fp->param_size && fp->params[0] == 'e') return 42;
    if(fp->param_size && fp->params[0]=='d')return directories(0);
    if(fp->param_size && fp->params[0]=='c')return directories(1);
    if(check_sysid())return 8;
    if(check_accounting(fp->proc_id))return 5;
    if(check_memory())return 3;
    if(check_directory())return 4;
    child = q9_fork("porttest", "spin", 4, 0);
    if (child < 0 || q9_sleep(5) < 0 || q9_send((uint32_t)child, 0) < 0 ||
        q9_wait(&status) != child) return 1;
    child = q9_fork("porttest", "exit", 4, 0);
    if (child < 0 || q9_wait(&status) != child || status != 42) return 2;
    q9_putln(Q9_PATH_STDOUT, "PREEMPT_WAIT_OK");
    return 0;
}
