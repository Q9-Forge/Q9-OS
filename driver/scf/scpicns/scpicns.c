/* Pi SCF console: the driver interprets /term's auxiliary module bindings. */
#include "io.h"
#include "abi.h"
#include "descriptor.h"
#include "../../video/winman/window.h"
struct state {
    struct q9a_console_devices devices;
    struct q9a_driver_instance control,winman,physical;
    unsigned window;
    uint64_t blink_period, cycles_per_ms;
    void *context;
    int (*quiesce)(void *,const struct q9a_driver_instance *,size_t);
    unsigned attempted;
};
/* Freestanding structure-copy helper. */
void *memcpy(void *dst,const void *src,size_t n)
{ unsigned char *d=dst;const unsigned char *s=src;while(n--) *d++=*s++;return dst; }
static int read_byte(void *ctx)
{
    struct state *s=ctx;
    if(s->window) return (int)q9a_driver_call(&s->winman,Q9D_READ,0,s->window-1);
    const struct q9a_driver_instance *input=s->devices.input.entry?&s->devices.input:&s->devices.mirror;
    return (int)q9a_driver_call(input,Q9D_READ,0,0);
}
static void write_byte(void *ctx,unsigned char c)
{
    struct state *s=ctx;
    if(s->window) {q9a_driver_call(&s->winman,Q9D_WRITE,c,s->window-1);return;}
    const struct q9a_driver_instance *output=s->devices.output.entry?&s->devices.output:&s->devices.mirror;
    (void)q9a_driver_call(output,Q9D_WRITE,c,0);
}
static void write_span(void *ctx,const unsigned char *bytes,unsigned int count)
{
    struct state *s=ctx;
    struct q9a_output_span span={bytes,count};
    q9a_driver_call(&s->winman,Q9D_WRITE_SPAN,(uintptr_t)&span,s->window-1);
}
static int control(void *ctx,uint32_t operation)
{
    struct state *s=ctx;
    if(operation==Q9A_CONSOLE_POLL) {
        if(s->window!=1) return 0;
        uint64_t now;
        __asm__ volatile("mrs %0,cntpct_el0":"=r"(now));
        return (int)q9a_driver_call(&s->winman,Q9D_POLL,(now/s->blink_period)&1,now/s->cycles_per_ms);
    }
    if(operation==Q9A_SS_READY) {
        if(!s->window) return -208;
        int n=(int)q9a_driver_call(&s->winman,Q9D_RX_COUNT,0,s->window-1);
        return n==0?-246:n;
    }
    if(operation==Q9A_SS_WSIZE)
        return s->window?(int)q9a_driver_call(&s->winman,Q9D_GRID,0,s->window-1):-208;
    return (int)q9a_driver_call(&s->control,Q9D_CONTROL,operation,0);
}
static void terminate(void *ctx)
{
    struct state *s=ctx;
    if(s->window)
        q9a_driver_call(&s->winman,Q9D_WINDOW_END,0,s->window-1);
}
static void session(void *ctx,struct q9a_session *info)
{
    struct state *s=ctx;
    q9a_driver_call(&s->winman,Q9D_SESSION,(uintptr_t)info,s->window-1);
}
static int get_status(void *ctx,uint32_t code,void *buffer,size_t size)
{
    struct state *s=ctx;
    if(s->window && code==Q9A_SS_CANVAS_MOUSE && buffer && size==sizeof(struct q9a_canvas_mouse))
        return (int)q9a_driver_call(&s->winman,Q9D_CANVAS_MOUSE,(uintptr_t)buffer,s->window-1);
    if(s->window && code==Q9A_SS_GPGROUP && buffer && size==sizeof(uint32_t)) {
        int group=(int)q9a_driver_call(&s->winman,Q9D_GP_GROUP,0,s->window-1);
        if(group<0) return group;
        *(uint32_t *)buffer=(uint32_t)group;
        return 0;
    }
    if(!s->window || (code!=Q9A_SS_GPLIST && code!=Q9A_SS_MOUSE)) return -208;
    return (int)q9a_driver_call(&s->winman,code==Q9A_SS_GPLIST?Q9D_GP_LIST:Q9D_MOUSE,
                                (uintptr_t)buffer,size);
}
static int quiesce(void *ctx)
{
    struct state *s=ctx;
    /* Preserve the update transport and diagnostics until the final handoff. */
    struct q9a_driver_instance keep[]={s->control,s->devices.output,s->devices.mirror,s->physical};
    return s->quiesce(s->context,keep,sizeof(keep)/sizeof(keep[0]));
}
int q9a_picns_start(void *ctx,size_t size,const struct q9a_device_config *config,
                   struct q9a_char_ops *ops,const struct q9a_device_environment *environment)
{
    if(!config || !environment || !environment->descriptor) return -225;
    if(environment->selection) {
        struct q9a_descriptor selector;
        if(config->port!=255 || !environment->available ||
           !q9a_descriptor_parse(environment->descriptor,&selector)) return -225;
        const char *next=(const char *)environment->descriptor->image+selector.candidates;
        int complete=1;
        for(unsigned j=0;j<selector.count;j++) {
            char name[33];
            name[0]='/';
            unsigned n=1;
            while((name[n++]=*next++)) {}
            int free=environment->available(environment->context,name);
            if(free<0) complete=0;
            if(free>0) {
                *environment->selection=j;
                return 0;
            }
        }
        if(complete && environment->instance) {
            /* The primary console and the ordered candidates occupy 1..count+1. */
            for(unsigned unit=selector.count+2;unit<=WM_COUNT;unit++) {
                char name[]="/w00";
                unsigned n=2;
                if(unit>=10) name[n++]+=(char)(unit/10);
                name[n++]+=(char)(unit%10);
                name[n]=0;
                if(environment->available(environment->context,name)) {
                    memcpy(environment->instance->name,name,sizeof name);
                    environment->instance->port=unit;
                    return 0;
                }
            }
        }
        return -221; /* CoWin SS.Open reports E$MNF on exhaustion. */
    }
    if(!ctx || !ops || size<sizeof(struct state) ||
       !environment->acquire || !environment->quiesce) return -225;
    struct state *s=ctx;
    /* A failed hardware start may leave DMA active; don't start it twice. */
    if(s->attempted) return -205;
    struct q9a_descriptor descriptor;
    if(!q9a_descriptor_parse(environment->descriptor,&descriptor) ||
       !q9a_descriptor_bindings(environment->descriptor,&descriptor)) return -225;
    if((!descriptor.bindings[Q9_BIND_INPUT].module[0] && !descriptor.bindings[Q9_BIND_MIRROR].module[0]) ||
       (!descriptor.bindings[Q9_BIND_OUTPUT].module[0] && !descriptor.bindings[Q9_BIND_MIRROR].module[0])) return -225;
    s->attempted=1;s->context=environment->context;s->quiesce=environment->quiesce;
    s->devices.magic=Q9A_CONSOLE_DEVICES_MAGIC;
    s->devices.allocate=environment->allocate;
    s->devices.release=environment->release;
    /* Port zero is an ordinary byte console (including /t0). Only the
       primary window starts physical hardware and maintenance services. */
    if(config->port>WM_COUNT) return -225;
    s->window=(unsigned)config->port;
    if(s->window) {
        const char *manager=s->window==1?"winman":descriptor.bindings[Q9_BIND_OUTPUT].module;
        int error=environment->acquire(s->context,manager,14,0,&s->winman);
        if(error) return error;
    }
    const unsigned roles[]={Q9_BIND_OUTPUT,Q9_BIND_INPUT,Q9_BIND_MIRROR,Q9_BIND_CONTROL};
    struct q9a_driver_instance *instances[]={&s->devices.output,&s->devices.input,&s->devices.mirror,&s->control};
    for(unsigned i=0;s->window<=1 && i<4;i++) {
        const struct q9a_device_binding *binding=&descriptor.bindings[roles[i]];
        if(!binding->module[0]) continue;
        int error=environment->acquire(s->context,binding->module,14,binding->ceiling,instances[i]);
        if(error) return error;
        /* Roles may share a single module instance. Start each instance once. */
        unsigned j;for(j=0;j<i;j++)
            if(instances[j]->entry==instances[i]->entry && instances[j]->data==instances[i]->data) break;
        if(j<i) { if(i==3) return -225;continue; }
        if(i==3) {
            if(s->window) {
                error=(int)q9a_driver_call(&s->winman,Q9D_START,(uintptr_t)&s->devices,sizeof(s->devices));
                if(error) return error;
                /* Maintenance output follows the primary text window. */
                s->physical=s->devices.output;s->devices.output=s->winman;
                uint64_t hz;
                __asm__ volatile("mrs %0,cntfrq_el0":"=r"(hz));
                s->blink_period=hz/2+1;
                s->cycles_per_ms=hz>=1000?hz/1000:1;
                if(environment->alias) memcpy(environment->alias,"/w1",4);
            }
            struct q9a_control_config control_config={environment->boot_context,s->devices,s,quiesce};
            error=(int)q9a_driver_call(instances[i],Q9D_START,(uintptr_t)&control_config,sizeof(control_config));
        } else error=(int)q9a_driver_call(instances[i],Q9D_START,(uintptr_t)&environment->services,0);
        if(error) return error;
    }
    if(!descriptor.window.type && s->window>1 && s->window<=WM_BASE) {
        unsigned x=(s->window-1)%WM_ACROSS, y=(s->window-1)/WM_ACROSS;
        unsigned left=x*WM_COLS/WM_ACROSS, height=WM_ROWS/WM_DOWN_COUNT;
        descriptor.window=(struct q9a_window_defaults){255,left,y*height,
            (x+1)*WM_COLS/WM_ACROSS-left,height,15,0,11,0,0xcc01};
    } else if(!descriptor.window.type && s->window>WM_BASE) {
        unsigned offset=(s->window-WM_BASE)*3;
        descriptor.window=(struct q9a_window_defaults){255,offset,offset,64,24,15,0,11,0,0xcc01};
    }
    if(s->window && descriptor.window.type &&
       q9a_driver_call(&s->winman,Q9D_WINDOW_DEFAULTS,(uintptr_t)&descriptor.window,s->window-1)) return -225;
    if(s->window && q9a_driver_call(&s->winman,Q9D_GRID,0,s->window-1)<=0) return -205;
    if(environment->terminate) *environment->terminate=terminate;
    if(s->window && environment->session) *environment->session=session;
    *ops=(struct q9a_char_ops){Q9A_IO_ABI,ctx,read_byte,write_byte,control,s->window?write_span:0,get_status};return 0;
}
