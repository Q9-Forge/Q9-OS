/* IOMan provides generic module lifetime services. Native instances remain
 * pinned until shutdown; failed STARTs retain storage because DMA may be live. */
static int native_module(struct state *s,const char *name,unsigned type,uint64_t ceiling,
                         unsigned start,uint32_t port,struct q9a_driver_instance *out)
{
    if(!s->deps.instantiate) return -208;
    struct q9a_module_view view={0};
    if(s->deps.link_module(s->deps.module_context,name,type,&view)) return -221;
    for(struct native_device *entry=s->native;entry;entry=entry->next) {
        if(entry->module.image!=view.image || entry->port!=port) continue;
        s->deps.unlink_module(s->deps.module_context,&view);
        if(entry->failed) return -205;
        *out=entry->storage.instance;
        return 0;
    }
    struct native_device *entry=s->deps.allocate(sizeof(*entry));
    if(!entry) {
        s->deps.unlink_module(s->deps.module_context,&view);
        return -207;
    }
    int error=s->deps.instantiate(s->deps.module_context,&view,ceiling,&entry->storage);
    if(error) {
        s->deps.release(entry,sizeof(*entry));
        s->deps.unlink_module(s->deps.module_context,&view);
        return error;
    }
    entry->module=view;
    entry->type=type;
    entry->port=port;
    entry->next=s->native;
    s->native=entry;
    *out=entry->storage.instance;
    if(start && q9a_driver_call(out,Q9D_START,(uintptr_t)&s->deps.services,port)) {
        entry->failed=1;
        return -205;
    }
    return 0;
}
static int native_acquire(void *ctx,const char *name,unsigned type,uint64_t ceiling,
                          struct q9a_driver_instance *out)
{ return native_module(ctx,name,type,ceiling,0,0,out); }
static int native_quiesce(void *ctx,const struct q9a_driver_instance *keep,size_t count)
{
    struct state *s=ctx;
    for(struct native_device *entry=s->native;entry;entry=entry->next) {
        if(entry->type!=14) continue;
        struct q9a_driver_instance *instance=&entry->storage.instance;
        size_t j;for(j=0;j<count;j++)
            if(instance->entry==keep[j].entry && instance->data==keep[j].data) break;
        if(j<count) continue;
        if(q9a_driver_call(instance,Q9D_STOP,0,0)) return -1;
    }
    return 0;
}
static void diagnostic(void *ctx,unsigned char ch)
{
    struct state *s=ctx;
    if(s->console_count) s->consoles[0].chars.write(s->consoles[0].chars.state,ch);
    else if(s->deps.services.diagnostic) s->deps.services.diagnostic(ch);
}
static int control(void *ctx,uint32_t operation)
{
    struct state *s=ctx;
    /* Compatibility control requests are handled by device services, not the
     * kernel's platform code. No module names are selected here. */
    if(operation==4) {
        const char *name=s->deps.system_device;
        if(!name) return -Q9_ERR_MNF;
        int error=attach_device(s,name);
        if(error) return error;
        struct remote_device *volume=remote_named(s,name);
        if(!volume || !volume->block.entry) return -Q9_ERR_UNKSVC;
        return (int)q9a_driver_call(&volume->block,Q9D_PROBE,0,0);
    }
    return s->console_count && s->consoles[0].chars.control?
        s->consoles[0].chars.control(s->consoles[0].chars.state,operation):-208;
}
