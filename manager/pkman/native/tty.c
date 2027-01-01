#include "q9char.h"
#include "q9raw.h"
#include "../common/pty.h"
_Static_assert(Q9_PTY_CAP>=Q9A_IO_SPAN,"an idle terminal takes a whole write");
struct tty { struct q9a_driver_instance device; unsigned unit; };
static int invoke(void *state,unsigned op,unsigned value)
{
    struct tty *t=state;
    return q9a_driver_call(&t->device,op,t->unit,value);
}
static int input(void *s) { return invoke(s,Q9_TTY_INPUT,0); }
static void output(void *s,unsigned char c) { (void)invoke(s,Q9_TTY_OUTPUT,c); }
static int accepts(void *s,unsigned count) { return invoke(s,Q9_TTY_ACCEPTS,count); }
static void terminate(void *s) { (void)invoke(s,Q9_TTY_CLOSE,0); }
static int control(void *s,uint32_t code)
{
    if(code==Q9A_SS_WSIZE) return Q9_PTY_GRID;
    return code==Q9A_SS_READY?invoke(s,Q9_TTY_READY,0):-208;
}
int q9_tty_init(void *state,size_t size,const struct q9a_device_config *config,
                struct q9a_char_ops *ops,const struct q9a_device_environment *env)
{
    struct tty *t=state;
    if(!t || size<sizeof *t || !env || !env->acquire || !ops || !env->terminate ||
       !config || config->port<1 || config->port>2 ||
       env->acquire(env->context,"pkdvr",14,0,&t->device)) return -225;
    t->unit=config->port-1;
    if(invoke(t,Q9_TTY_OPEN,0)) return -246;
    *env->terminate=terminate;
    *ops=(struct q9a_char_ops){Q9A_IO_ABI,t,input,output,control,0,0,0,accepts};
    return 0;
}
