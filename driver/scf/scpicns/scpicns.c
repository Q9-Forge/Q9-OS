/* Pi SCF console: the driver interprets /term's auxiliary module bindings. */
#include "io.h"
#include "descriptor.h"
struct state {
    struct q9a_console_devices devices;
    struct q9a_driver_instance control;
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
    const struct q9a_driver_instance *input=s->devices.input.entry?&s->devices.input:&s->devices.mirror;
    return (int)q9a_driver_call(input,Q9D_READ,0,0);
}
static void write_byte(void *ctx,unsigned char c)
{
    struct state *s=ctx;
    const struct q9a_driver_instance *output=s->devices.output.entry?&s->devices.output:&s->devices.mirror;
    (void)q9a_driver_call(output,Q9D_WRITE,c,0);
}
static int control(void *ctx,uint32_t operation)
{ struct state *s=ctx;return (int)q9a_driver_call(&s->control,Q9D_CONTROL,operation,0); }
static int quiesce(void *ctx)
{
    struct state *s=ctx;
    /* Preserve the update transport and diagnostics until the final handoff. */
    struct q9a_driver_instance keep[]={s->control,s->devices.output,s->devices.mirror};
    return s->quiesce(s->context,keep,sizeof(keep)/sizeof(keep[0]));
}
int q9a_picns_start(void *ctx,size_t size,const struct q9a_device_config *config,
                   struct q9a_char_ops *ops,const struct q9a_device_environment *environment)
{
    (void)config;
    if(size<sizeof(struct state) || !environment || !environment->descriptor ||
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
    const unsigned roles[]={Q9_BIND_OUTPUT,Q9_BIND_INPUT,Q9_BIND_MIRROR,Q9_BIND_CONTROL};
    struct q9a_driver_instance *instances[]={&s->devices.output,&s->devices.input,&s->devices.mirror,&s->control};
    for(unsigned i=0;i<4;i++) {
        const struct q9a_device_binding *binding=&descriptor.bindings[roles[i]];
        if(!binding->module[0]) continue;
        int error=environment->acquire(s->context,binding->module,14,binding->ceiling,instances[i]);
        if(error) return error;
        /* Roles may share a single module instance. Start each instance once. */
        unsigned j;for(j=0;j<i;j++)
            if(instances[j]->entry==instances[i]->entry && instances[j]->data==instances[i]->data) break;
        if(j<i) { if(i==3) return -225;continue; }
        if(i==3) {
            struct q9a_control_config control_config={environment->boot_context,s->devices,s,quiesce};
            error=(int)q9a_driver_call(instances[i],Q9D_START,(uintptr_t)&control_config,sizeof(control_config));
        } else error=(int)q9a_driver_call(instances[i],Q9D_START,(uintptr_t)&environment->services,0);
        if(error) return error;
    }
    *ops=(struct q9a_char_ops){Q9A_IO_ABI,ctx,read_byte,write_byte,control};return 0;
}
