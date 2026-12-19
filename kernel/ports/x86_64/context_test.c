#include "process.h"
#include "q9k64_arch.h"
#include "native_call.h"
#include "fiber.h"

extern void q9a_vectors(void),q9a_enter_user(struct frame *),q9a_puts(const char *);
extern void q9a_switch_fiber(struct q9a_fiber *,const struct q9a_fiber *);
extern uint64_t dirs[];
static struct q9a_fiber caller,worker;
static uint64_t scratch[1024] __attribute__((aligned(16)));
static unsigned stage;
static struct frame first,second;
#define CHECK(x) do { if(!(x)) q9k64_test_finish(1); } while(0)
static void run(uintptr_t arg)
{
    CHECK(arg==123);
    stage=1;
    q9a_switch_fiber(&worker,&caller);
    stage=2;
    q9a_switch_fiber(&worker,&caller);
}
__attribute__((section(".user"))) static void user(void)
{
    struct q9_native_result r=q9_native_call(42,1,2,3,4);
    if(r.value==5 && r.extra==6 && r.remaining==7)
        __asm__ volatile("cli"); /* privileged operation must raise #GP */
    __asm__ volatile("ud2");
}
void test_context(void)
{
    worker.sp=(uintptr_t)(scratch+1024);
    worker.argument=123;
    worker.saved[11]=(uintptr_t)run;
    q9a_switch_fiber(&caller,&worker);
    CHECK(stage==1);
    q9a_switch_fiber(&caller,&worker);
    CHECK(stage==2);
    q9k64_set_exception_vector((uintptr_t)q9a_vectors);
    /* One test-only leaf outside the kernel, loader and firmware. */
    dirs[1]|=4;
    __asm__ volatile("invlpg (%0)"::"r"((uintptr_t)user):"memory");
    first.pc=(uintptr_t)user;
    first.sp=0x300000-8;
    first.pstate=q9k64_initial_user_status();
    second=first;
    second.sp-=4096;
    q9a_enter_user(&first);
}
void q9a_kernel_fault(void) { q9k64_test_finish(1); }
struct frame *q9a_interrupt(struct frame *f) { (void)f; q9k64_test_finish(1); }
struct frame *q9a_exception(struct frame *f,uint64_t cause)
{
    if(stage<5) {
        CHECK(cause==128 && f->x[8]==42 && f->x[0]==1 && f->x[1]==2 &&
              f->x[2]==3 && f->x[3]==4);
        if(stage++==2) {
            first=*f;
            first.pc-=4;
            return &second;
        }
        if(stage==4) {
            CHECK(f->sp+4096==first.sp);
            return &first;
        }
        CHECK(f->sp==first.sp);
        f->x[0]=5; f->x[1]=6; f->x[2]=7;
        return f;
    }
    CHECK(cause==13);
    q9a_puts("Q9 x86-64: CONTEXT PASS\r\n");
    q9k64_test_finish(0);
}
