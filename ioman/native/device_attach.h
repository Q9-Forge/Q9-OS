#include "../../include/q9errno.h"
#include "../core/attachment.h"
/* Descriptor/module validation and lazy backend attachment. Included by ioman.c. */
/* Keep the repeated callback checks in one copy within this module. */
static __attribute__((noinline)) int callable(const struct q9a_module_view *v, uintptr_t address)
{
    return q9a_module_code_address(v->image,v->size,address);
}
static int same_text(const char *a, const char *b)
{
    unsigned int i=0;
    while (a[i] && a[i]==b[i]) i++;
    return a[i]==b[i];
}
static int same_device(const char *device, const char *path)
{
    if (q9_device_suffix(device,path)) return 1;
    /* "<device>@" names the raw device; its manager decides about it. */
    unsigned int i=0;
    while (device[i] && device[i]==path[i]) i++;
    return i>1 && !device[i] && path[i]=='@' && !path[i+1];
}
static struct console_device *console_named(struct state *s,const char *path)
{
    for(unsigned int i=0;i<CONSOLES;i++)
        if(s->consoles[i].attached && same_device(s->consoles[i].name,path)) return &s->consoles[i];
    return 0;
}
/* Duplicated and inherited paths stay busy until the last close. */
static int console_available(void *context,const char *name)
{
    struct state *s=context;
    struct console_device *c=console_named(s,name);
    if(c) {
        return !c->binding->holds && !c->binding->paths;
    }
    struct q9a_io_dependencies *deps=&s->deps;
    struct q9a_module_view module={0};
    if(deps->link_module(deps->module_context,name+1,15,&module)) return -1;
    struct q9a_descriptor d;
    int ok=q9a_descriptor_parse(&module,&d) && !d.count;
    deps->unlink_module(deps->module_context,&module);
    return ok;
}
/* A local file manager consumes the same owned path jobs as the remote
 * backend. Its gate restores x28 around every call into private module data. */
static unsigned local_resolve(void *ctx,unsigned fd)
{
    struct remote_device *r=ctx;
    struct state *s=r->owner;
    if(!s->caller || fd>=32) return 0;
    unsigned id=s->caller->paths[fd];
    if(!id || id>s->manager.capacity || !s->references[id]) return 0;
    const Q9IOMAN_Path *p=&s->paths[id-1];
    return p->backend==&r->backend ? p->backend_path+1U : 0;
}
static void local_submit(void *ctx,struct q9a_rfm_job *job)
{
    if(q9a_driver_call(ctx,Q9D_FILE_JOB,(uintptr_t)job,sizeof(*job))) {
        job->result=-244;job->done=1;
    }
}
static void local_cancel(void *ctx,struct q9a_rfm_job *job) { (void)ctx;(void)job; }
static void local_poll(void *ctx) { (void)ctx; }
static void local_service_poll(void *ctx) { (void)q9a_driver_call(ctx,Q9D_POLL,0,0); }
static int local_interrupt(void *ctx,uint32_t id) { (void)ctx;(void)id;return 0; }
static int register_alias(struct state *s,struct remote_device *r,const char *name)
{
    unsigned a=0;
    while(a<Q9A_REMOTE_DEVICES && s->aliases[a].device) ++a;
    if(a==Q9A_REMOTE_DEVICES) return -1;
    unsigned i=0;
    do { s->aliases[a].name[i]=name[i]; } while(name[i++]);
    if(q9ioman_register_backend(&s->manager,s->aliases[a].name,&r->backend,r)) return -1;
    s->aliases[a].device=r;
    return 0;
}

static int attachment_link(void *context,const char *name,unsigned type,void *result)
{
    const struct q9a_io_dependencies *deps=context;
    return deps->link_module(deps->module_context,name,type,result);
}

struct local_attachment {
    struct state *state;
    const char *name;
    const struct q9a_block_descriptor *config;
    struct q9a_module_view *manager;
    struct remote_device *device;
    struct q9_block_manager_config start;
    struct q9a_native_allocation storage;
    int registered;
};

static int local_attach_prepare(void *context)
{
    struct local_attachment *attach=context;
    struct state *s=attach->state;
    const struct q9a_block_descriptor *config=attach->config;
    struct q9a_io_dependencies *deps=&s->deps;
    if(!deps->instantiate || attachment_link(deps,config->manager,Q9_ATTACH_MANAGER,attach->manager))
        return -Q9_ERR_MNF;
    struct remote_device *r=attach->device;
    attach->start=(struct q9_block_manager_config){
        .abi=Q9_BLOCK_MANAGER_ABI,.partition=config->partition,.mode=config->mode,
        .seconds=deps->seconds
    };
    unsigned i=0;
    do { attach->start.device[i]=attach->name[i]; } while(attach->name[i++]);
    int error=native_module(s,config->driver,Q9_ATTACH_DRIVER,0,1,config->port,&attach->start.block);
    if(error) return error;
    memcpy(r->name,attach->start.device,sizeof(r->name));
    if(q9ioman_register_backend(&s->manager,r->name,&r->backend,r)) return -Q9_ERR_BMODE;
    attach->registered=1;
    return 0;
}

static int local_attach_start(void *context)
{
    struct local_attachment *attach=context;
    const struct q9a_io_dependencies *deps=&attach->state->deps;
    int error=deps->instantiate(deps->module_context,attach->manager,0,&attach->storage);
    if(error) return error;
    struct q9_local_manager_config local={
        Q9_LOCAL_MANAGER_ABI,attach->start.block,attach->device,local_resolve
    };
    int volume=attach->config->partition!=0;
    return q9a_driver_call(&attach->storage.instance,Q9D_START,
                           volume?(uintptr_t)&attach->start:(uintptr_t)&local,
                           volume?sizeof(attach->start):sizeof(local)) ? -Q9_ERR_BMODE : 0;
}

static void local_attach_publish(void *context)
{
    struct local_attachment *attach=context;
    struct remote_device *r=attach->device;
    const struct q9a_block_descriptor *config=attach->config;
    if(config->partition) r->block=attach->start.block;
    r->fileman=attach->storage;
    r->manager_state=&r->fileman.instance;
    r->ops=(struct q9a_rfm_ops){.abi=Q9A_RFM_ABI,.submit=local_submit,
        .cancel=local_cancel,.poll=config->partition?local_poll:local_service_poll,.interrupt=local_interrupt};
    memcpy(r->manager,config->manager,sizeof(r->manager));
    memcpy(r->driver,config->driver,sizeof(r->driver));
    r->partition=config->partition;
    r->port=config->port;
    r->mode=config->mode;
    r->attached=1;
    r->next_local=attach->state->locals;
    attach->state->locals=r;
}

static void local_attach_discard(void *context)
{
    struct local_attachment *attach=context;
    struct state *s=attach->state;
    if(attach->registered) q9ioman_unregister_backend(&s->manager,attach->device->name);
    if(attach->storage.allocation) s->deps.release(attach->storage.allocation,attach->storage.size);
    s->deps.release(attach->device,sizeof(*attach->device));
}

/* Keep one writable view of any partition. Aliases preserve access rights and format. */
static int attach_local(struct state *s,const char *name,
                         const struct q9a_block_descriptor *config,
                         struct q9a_module_view *manager)
{
    for(struct remote_device *other=s->locals;other;other=other->next_local) {
        if(other->port!=config->port || other->partition!=config->partition ||
           !same_text(other->driver,config->driver)) continue;
        if(other->mode!=config->mode || !same_text(other->manager,config->manager)) return -1;
        return register_alias(s,other,name);
    }
    /* Local disks do not occupy the transport slots reserved for remote drives. */
    struct remote_device *r=s->deps.allocate(sizeof(*r));
    if(!r) return -Q9_ERR_MEMFUL;
    *r=(struct remote_device){.owner=s,
        .backend={.open=remote_open,.operate=remote_operate,.close=remote_close}};
    static const struct q9_attachment_ops ops={
        local_attach_prepare,local_attach_start,local_attach_publish,local_attach_discard
    };
    struct local_attachment attach={.state=s,.name=name,.config=config,.manager=manager,.device=r};
    return q9_attachment_start(&ops,&attach);
}
struct remote_attachment {
    struct state *state;
    const char *name;
    const struct q9a_remote_descriptor *config;
    struct attachment_modules modules;
    struct remote_device *device;
    size_t manager_size,transport_size;
};

static int register_route(struct state *s,const char *name,struct remote_device *r)
{
    return q9ioman_register_backend(&s->manager,name,&r->backend,r) ? -Q9_ERR_BMODE : 0;
}

static int reserve_remote(struct remote_attachment *a)
{
    struct state *s=a->state;
    const struct q9a_io_dependencies *deps=&s->deps;
    unsigned slot;
    for(slot=0;slot<s->remote_count && s->remotes[slot].attached;++slot) {}
    if(slot==s->remote_count) return -Q9_ERR_BMODE;
    struct remote_device *r=&s->remotes[slot];
    a->device=r;
    unsigned n=0;
    do { r->name[n]=a->name[n]; } while(a->name[n++]);
    a->manager_size=deps->remote_state?deps->remote_size:Q9A_RFM_STATE_SIZE;
    a->transport_size=deps->transport_state?deps->transport_size:Q9A_DWIO_STATE_SIZE;
    r->manager_state=deps->remote_state?(char *)deps->remote_state+slot*a->manager_size:
        deps->allocate(a->manager_size);
    r->transport_state=deps->transport_state?(char *)deps->transport_state+slot*a->transport_size:
        deps->allocate(a->transport_size);
    return r->manager_state && r->transport_state ? 0 : -Q9_ERR_BMODE;
}

static void publish_remote(struct state *s,struct remote_device *r)
{
    (void)s;
    r->attached=1;
}

static void release_remote(struct state *s,struct remote_device *r)
{
    const struct q9a_io_dependencies *deps=&s->deps;
    if(r->abort_transport) r->abort_transport(r->transport_state);
    if(r->transport_state && !deps->transport_state) deps->release(r->transport_state,Q9A_DWIO_STATE_SIZE);
    if(r->manager_state && !deps->remote_state) deps->release(r->manager_state,Q9A_RFM_STATE_SIZE);
    *r=(struct remote_device){.owner=s,.backend={.open=remote_open,.operate=remote_operate,.close=remote_close}};
}

static void remove_remote_aliases(struct state *s,struct remote_device *r)
{
    for(unsigned i=0;i<Q9A_REMOTE_DEVICES;++i) {
        if(s->aliases[i].device!=r) continue;
        q9ioman_unregister_backend(&s->manager,s->aliases[i].name);
        s->aliases[i].device=0;
    }
}

static struct remote_device *remote_by_handle(struct state *s,uint64_t handle)
{
    if(handle)
        for(unsigned i=0;i<s->remote_count;++i)
            if(s->remotes[i].attached && s->remotes[i].handle==handle) return &s->remotes[i];
    return 0;
fail:
    deps->release(r,sizeof(*r));
    return -1;
}

#include "attachment_kinds.h"

static int attach_device(struct state *s, const char *pathname)
{
    int rc=attach_for_open(s,pathname,0,0);
    if(!rc) {
        struct console_device *c=console_named(s,pathname);
        if(c) { detach_idle(s,c); return -Q9_ERR_BMODE; }
    }
    return rc;
}
static int attach_for_open(struct state *s,const char *pathname,char *resolved,int explicit_attach)
{
    struct q9a_io_dependencies *deps = &s->deps;
    if (!pathname || pathname[0] != '/' || !deps->link_module || !deps->unlink_module) return -225;
    if (s->sound.entry && same_device(s->sound_name,pathname)) return 0;
    if ((s->pipe_attached && same_device(s->pipe_name,pathname)) || console_named(s,pathname) || remote_named(s,pathname)) return 0;
    char name[33];
    unsigned i = q9_device_component(pathname, name, sizeof name);
    if (!i) return -Q9_ERR_BPNAM;
    int error=-Q9_ERR_BMODE;
    struct q9a_module_view descriptor={0},manager={0},driver={0};
    if(deps->link_module(deps->module_context,name+1,15,&descriptor)) return -221;
    if(!q9a_desc_range(descriptor.entry,72,descriptor.name)) goto invalid;
    unsigned int kind=q9a_read16(descriptor.image+descriptor.entry+12);
    if(explicit_attach && kind!=0 && kind!=2 && kind!=0x8000) {
        deps->unlink_module(deps->module_context,&descriptor);
        return -208;
    }
    if(kind==3) {
        int n=sound_attach(s,name,&descriptor);
        if(n) deps->unlink_module(deps->module_context,&descriptor);
        return n;
    }
    if(kind==0) {
        struct q9a_descriptor config;
        if(!q9a_descriptor_parse(&descriptor,&config) || config.device.mode!=3) goto invalid;
        if(config.count) {
            if(!resolved || pathname[i]) goto invalid;
            if(deps->link_module(deps->module_context,config.driver,14,&driver)) {
                deps->unlink_module(deps->module_context,&descriptor);
                return -Q9_ERR_MNF;
            }
            if(!callable(&driver,(uintptr_t)driver.image+driver.entry)) goto invalid;
            unsigned index=config.count;
            struct q9a_instance_request instance={0};
            struct q9a_device_environment env={.descriptor=&descriptor,.context=s,
                .available=console_available,.selection=&index,.instance=&instance};
            q9a_char_init select=(q9a_char_init)(uintptr_t)(driver.image+driver.entry);
            int rc=select(0,0,&config.device,0,&env);
            if(!rc && instance.name[0]) {
                /* The selector owns the name and port. Attach only a registered
                   descriptor, with the same lifetime as any other device. */
                if(instance.name[0]!='/' || !instance.name[1] || instance.name[32]) goto invalid;
                for(unsigned j=1;instance.name[j];j++) {
                    char ch=instance.name[j];
                    if((ch<'a'||ch>'z') && (j==1||ch<'0'||ch>'9')) goto invalid;
                }
                memcpy(name,instance.name,sizeof name);
                memcpy(resolved,name,sizeof name);
                deps->unlink_module(deps->module_context,&driver);
                driver=(struct q9a_module_view){0};
                if(console_named(s,name)) {
                    deps->unlink_module(deps->module_context,&descriptor);
                    return 0;
                }
                /* A previous attachment may have left a resident descriptor. */
                struct q9a_module_view selected={0};
                rc=deps->link_module(deps->module_context,name+1,15,&selected);
                if(rc==-221 && deps->create_descriptor)
                    rc=deps->create_descriptor(deps->module_context,&descriptor,&instance,&selected);
                deps->unlink_module(deps->module_context,&descriptor);
                if(rc) return rc;
                descriptor=selected;
                if(!q9a_descriptor_parse(&descriptor,&config) || config.count ||
                   config.device.mode!=3 || config.device.port!=instance.port) goto invalid;
            } else {
                if(!rc) {
                    if(index>=config.count) goto invalid;
                    const char *next=(const char *)descriptor.image+config.candidates;
                    for(unsigned j=0;j<index;j++) while(*next++) {}
                    resolved[0]='/';
                    unsigned n=1;
                    while((resolved[n++]=*next++)) {} /* validated by descriptor_parse */
                }
                deps->unlink_module(deps->module_context,&driver);
                deps->unlink_module(deps->module_context,&descriptor);
                return rc ? rc : attach_for_open(s,resolved,0,explicit_attach);
            }
        }
        error=attach_console(s,name,&descriptor,&config);
    } else if(kind==2) {
        struct q9a_pipe_descriptor config;
        if(s->pipe_attached || !q9a_pipe_descriptor_parse(&descriptor,&config)) goto invalid;
        error=attach_pipe(s,name,&descriptor,&config);
    } else if(kind==1 || kind==0x8001) {
        struct q9a_block_descriptor config={0};
        if(!q9a_local_descriptor_parse(&descriptor,&config,kind)) goto invalid;
        error=attach_local(s,name,&config,&manager);
    } else if(kind==0x8000) {
        if(!deps->switch_fiber || !deps->counter) goto invalid;
        struct q9a_remote_descriptor config;
        if(!q9a_remote_descriptor_parse(&descriptor,&config)) goto invalid;
        /* The same manager, driver and port: another name for an attached drive. */
        for(unsigned int d=0;d<s->remote_count;d++) {
            struct remote_device *r=&s->remotes[d];
            if(!r->attached || r->partition || r->port!=config.device.port || !same_text(r->manager,config.manager) ||
               !same_text(r->driver,config.driver)) continue;
            if(register_alias(s,r,name)) goto invalid;
            deps->unlink_module(deps->module_context,&descriptor);
            return 0;
        }
        error=attach_remote(s,name,&descriptor,&config);
    } else goto invalid;
    if(!error) return 0;
invalid:
    if(driver.image) deps->unlink_module(deps->module_context,&driver);
    if(manager.image) deps->unlink_module(deps->module_context,&manager);
    if(descriptor.image) deps->unlink_module(deps->module_context,&descriptor);
    return error;
}

/* Registration prefixes may move independently of a backend's path table. */
static int backend_busy(const struct state *s,const Q9IOMAN_BackendOps *backend)
{
    for(unsigned i=0;i<s->manager.capacity;++i)
        if(s->paths[i].route_prefix && s->paths[i].backend==backend) return 1;
    return 0;
}

static int detach_pipe(struct state *s)
{
    if(!s->pipe_holds) return -Q9_ERR_MNF;
    if(s->pipe_holds>1) { --s->pipe_holds; return 0; }
    if(!s->pipe.discard_unused) return -Q9_ERR_UNKSVC;
    if(q9ioman_unregister_backend(&s->manager,s->pipe_name)) return -Q9_ERR_DEVBSY;
    s->pipe.discard_unused(s->pipe_state);
    s->deps.release(s->pipe_state,Q9_PIPE_STATE_SIZE);
    unlink_attachment(&s->deps,&s->pipe_modules);
    s->pipe_modules=(struct attachment_modules){0};
    s->pipe=(struct q9_pipe_ops){0};
    s->pipe_state=0;
    s->pipe_attached=s->pipe_handle=s->pipe_holds=0;
    return 0;
}

static int detach_remote(struct state *s,struct remote_device *r)
{
    if(!r->holds) return -Q9_ERR_MNF;
    if(r->holds>1) { --r->holds; return 0; }
    if(backend_busy(s,&r->backend) || r->deferred_closes || (r->close_busy && !r->close_job.done))
        return -Q9_ERR_DEVBSY;
    for(unsigned i=0;i<s->process_capacity;++i)
        if(s->processes[i] && s->processes[i]->pending_device==r) return -Q9_ERR_DEVBSY;
    if(!r->stop_transport) return -Q9_ERR_UNKSVC;
    int error=r->stop_transport(r->transport_state);
    if(error) return error;
    if(q9ioman_unregister_backend(&s->manager,r->name)) return -Q9_ERR_DEVBSY;
    remove_remote_aliases(s,r);
    struct attachment_modules modules=r->modules;
    release_remote(s,r);
    unlink_attachment(&s->deps,&modules);
    return 0;
}

struct device_hold { unsigned handle,*holds; };

static struct device_hold find_device_hold(struct state *s,const char *name)
{
    struct console_device *c=console_named(s,name);
    for(unsigned i=0;!c && i<s->console_count;i++)
        if(s->consoles[i].attached && same_text(s->consoles[i].alias,name)) c=&s->consoles[i];
    if(c) return (struct device_hold){c->binding->handle,&c->binding->holds};
    if(s->pipe_attached && same_text(s->pipe_name,name))
        return (struct device_hold){s->pipe_handle,&s->pipe_holds};
    struct remote_device *r=remote_named(s,name);
    if(r && r->handle) return (struct device_hold){r->handle,&r->holds};
    return (struct device_hold){0};
}

/* Explicit attachment holds are separate from local path references.
 * Handles are opaque integers, never a pointer to the EL1 device table. */
static int64_t device_reference(struct state *s,const struct q9a_io_request *r)
{
    if(r->service==Q9A_I_DETACH) {
        for(unsigned i=0;i<s->console_count;i++) {
            struct console_device *c=&s->consoles[i];
            if(!c->attached || c->binding->handle!=r->path) continue;
            if(!c->binding->holds) return -221;
            c->binding->holds--;
            detach_idle(s,c);
            return 0;
        }
        if(s->pipe_attached && s->pipe_handle==r->path) return detach_pipe(s);
        struct remote_device *remote=remote_by_handle(s,r->path);
        return remote ? detach_remote(s,remote) : -Q9_ERR_MNF;
    }
    const char *p=(const char *)r->buffer;
    if(!p || (r->argument>3 && r->argument!=Q9A_ATTACH_ENSURE && r->argument!=Q9A_ATTACH_LOOKUP))
        return -225;
    if(*p=='/') ++p;
    char name[33]={'/'};
    unsigned n=1;
    while(*p) {
        char ch=*p++;
        if(ch>='A' && ch<='Z') ch+='a'-'A';
        if(n>=sizeof(name)-1 || ((ch<'a'||ch>'z') && (n==1||ch<'0'||ch>'9'))) return -215;
        name[n++]=ch;
    }
    if(n==1) return -215;
    if(alias_lookup(s->path_aliases,name)) {
        char expanded[256];
        int error=resolve_path(s,expanded,0,name);
        if(error) return error;
        unsigned i=1;
        while(expanded[i] && expanded[i]!='/') ++i;
        if(expanded[i] || i>=sizeof(name)) return -215;
        memcpy(name,expanded,i+1);
    }
    struct device_hold device=find_device_hold(s,name);
    if(r->argument==Q9A_ATTACH_LOOKUP)
        return device.holds && *device.holds ? (int64_t)device.handle : -Q9_ERR_MNF;
    if(!device.holds) {
        int error=attach_for_open(s,name,name,1);
        if(error) return error;
        device=find_device_hold(s,name);
        if(!device.holds) return -Q9_ERR_UNKSVC;
    }
    if(*device.holds==UINT32_MAX) return -Q9_ERR_DEVBSY;
    if(!*device.holds || r->argument!=Q9A_ATTACH_ENSURE) ++*device.holds;
    return device.handle;
}
