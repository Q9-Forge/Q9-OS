#include "../../include/q9errno.h"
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
    unsigned int i=0;
    while (device[i] && device[i]==path[i]) i++;
    /* "<device>@" names the raw device (OS-9 convention); its manager decides about it. */
    return i && !device[i] && (!path[i] || path[i]=='/' || (path[i]=='@' && !path[i+1]));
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

/* The descriptor selects the manager. Keep a single writable view of any
 * partition and reject aliases that would change access rights or format. */
static int attach_local(struct state *s,const char *name,
                         const struct q9a_block_descriptor *config,
                         struct q9a_module_view *manager)
{
    struct q9a_io_dependencies *deps=&s->deps;
    for(struct remote_device *other=s->locals;other;other=other->next_local) {
        if(other->partition!=config->partition ||
           !same_text(other->driver,config->driver)) continue;
        if(other->mode!=config->mode || !same_text(other->manager,config->manager)) return -1;
        return register_alias(s,other,name);
    }
    if(!deps->instantiate ||
       deps->link_module(deps->module_context,config->manager,13,manager)) return -1;
    /* Local disks do not occupy the transport slots reserved for remote drives. */
    struct remote_device *r=deps->allocate(sizeof(*r));
    if(!r) return -Q9_ERR_MEMFUL;
    *r=(struct remote_device){.owner=s,
        .backend={.open=remote_open,.operate=remote_operate,.close=remote_close}};
    struct q9_block_manager_config start={.abi=Q9_BLOCK_MANAGER_ABI,
        .partition=config->partition,.mode=config->mode};
    unsigned i=0;
    do { start.device[i]=name[i]; } while(name[i++]);
    if(native_module(s,config->driver,14,0,1,&start.block)) goto fail;
    /* Reserve the name before START so success needs no fallible operations. */
    memcpy(r->name,start.device,sizeof(r->name));
    if(q9ioman_register_backend(&s->manager,r->name,&r->backend,r)) goto fail;
    struct q9a_native_allocation storage={0};
    struct q9_local_manager_config local={Q9_LOCAL_MANAGER_ABI,start.block,r,local_resolve};
    int volume=config->partition!=0;
    if(deps->instantiate(deps->module_context,manager,0,&storage) ||
       q9a_driver_call(&storage.instance,Q9D_START,volume?(uintptr_t)&start:(uintptr_t)&local,
                       volume?sizeof(start):sizeof(local))) {
        q9ioman_unregister_backend(&s->manager,r->name);
        if(storage.allocation) deps->release(storage.allocation,storage.size);
        goto fail;
    }
    if(volume) r->block=start.block;
    r->fileman=storage;
    r->manager_state=&r->fileman.instance;
    r->ops=(struct q9a_rfm_ops){.abi=Q9A_RFM_ABI,.submit=local_submit,
        .cancel=local_cancel,.poll=volume?local_poll:local_service_poll,.interrupt=local_interrupt};
    memcpy(r->manager,config->manager,sizeof(r->manager));
    memcpy(r->driver,config->driver,sizeof(r->driver));
    r->partition=config->partition;
    r->mode=config->mode;
    r->attached=1;
    r->next_local=s->locals;
    s->locals=r;
    return 0;
fail:
    deps->release(r,sizeof(*r));
    return -1;
}
static int attach_device(struct state *s, const char *pathname)
{
    int rc=attach_for_open(s,pathname,0,0);
    if(!rc) {
        struct console_device *c=console_named(s,pathname);
        if(c) { detach_idle(s,c); return -Q9_ERR_BMODE; }
    }
    return rc;
}
static int attach_for_open(struct state *s,const char *pathname,char *resolved,int scf_only)
{
    struct q9a_io_dependencies *deps = &s->deps;
    if (!pathname || pathname[0] != '/' || !deps->link_module || !deps->unlink_module) return -225;
    if (s->sound.entry && same_device(s->sound_name,pathname)) return 0;
    if ((s->pipe_attached && same_device(s->pipe_name,pathname)) || console_named(s,pathname) || remote_named(s,pathname)) return 0;
    char name[33]; name[0]='/'; unsigned int i;
    for (i=1;i<sizeof(name)-1 && pathname[i] && pathname[i]!='/' && pathname[i]!='@';i++) {
        char c=pathname[i]; if(c>='A'&&c<='Z') c+='a'-'A';
        if ((c<'a'||c>'z') && (i==1||c<'0'||c>'9')) return -215;
        name[i]=c;
    }
    if(i==1 || (pathname[i] && pathname[i]!='/' && !(pathname[i]=='@' && !pathname[i+1]))) return -215;
    name[i]=0;
    struct console_device *building=0;
    struct q9a_module_view descriptor={0},manager={0},driver={0};
    if(deps->link_module(deps->module_context,name+1,15,&descriptor)) return -221;
    if(!q9a_desc_range(descriptor.entry,72,descriptor.name)) goto invalid;
    unsigned int kind=q9a_read16(descriptor.image+descriptor.entry+12);
    if(scf_only && kind!=0) {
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
                return rc ? rc : attach_for_open(s,resolved,0,scf_only);
            }
        }
        unsigned int slot;
        for(slot=0;slot<CONSOLES && s->consoles[slot].attached;slot++) { }
        if(slot==CONSOLES) goto invalid;
        struct console_device *console=&s->consoles[slot];
        building=console;
        struct console_binding *binding=deps->allocate(sizeof(*binding));
        if(!binding) goto invalid;
        memset(binding,0,sizeof(*binding));
        console->binding=binding;
        if(deps->link_module(deps->module_context,config.manager,13,&manager) ||
            deps->link_module(deps->module_context,config.driver,14,&driver)) goto invalid;
        if(!callable(&manager,(uintptr_t)manager.image+manager.entry) || !callable(&driver,(uintptr_t)driver.image+driver.entry)) goto invalid;
        console->driver_size=Q9A_CHAR_STATE_SIZE;
        console->driver_state=deps->allocate(console->driver_size);
        console->manager_state=deps->allocate(Q9A_SCF_STATE_SIZE);
        if(!console->driver_state || !console->manager_state) goto invalid;
        q9a_char_init init_driver=(q9a_char_init)(uintptr_t)(driver.image+driver.entry);
        struct q9a_device_environment environment={&descriptor,s,native_acquire,native_quiesce,
            deps->services,deps->boot_context,console->alias,0,0,0,&console->session,&binding->terminate,
            deps->allocate,deps->release};
        struct q9a_char_ops chars={0};
        if(init_driver(console->driver_state,console->driver_size,&config.device,&chars,&environment) || chars.abi!=Q9A_IO_ABI ||
            chars.state!=console->driver_state || !callable(&driver,(uintptr_t)chars.read) || !callable(&driver,(uintptr_t)chars.write) ||
            (binding->terminate && !callable(&driver,(uintptr_t)binding->terminate)) ||
            (console->session && !callable(&driver,(uintptr_t)console->session)) ||
            (chars.control && !callable(&driver,(uintptr_t)chars.control)) ||
            (chars.get_status && !callable(&driver,(uintptr_t)chars.get_status)) ||
            (chars.set_status && !callable(&driver,(uintptr_t)chars.set_status)) ||
            (chars.accepts && !callable(&driver,(uintptr_t)chars.accepts)) ||
            (chars.write_span && !callable(&driver,(uintptr_t)chars.write_span))) goto invalid;
        q9a_scf_init init_manager=(q9a_scf_init)(uintptr_t)(manager.image+manager.entry);
        if(init_manager(console->manager_state,Q9A_SCF_STATE_SIZE,&chars,&config.path,&config.unit,&binding->ops) ||
            binding->ops.abi!=Q9A_IO_ABI || !callable(&manager,(uintptr_t)binding->ops.open) ||
            !callable(&manager,(uintptr_t)binding->ops.read) || !callable(&manager,(uintptr_t)binding->ops.write) ||
            !callable(&manager,(uintptr_t)binding->ops.close) || !callable(&manager,(uintptr_t)binding->ops.getstat) ||
            !callable(&manager,(uintptr_t)binding->ops.cancel) || !callable(&manager,(uintptr_t)binding->ops.setstat)) goto invalid;
        for(i=0;name[i];i++) console->name[i]=name[i]; console->name[i]=0;
        console->chars=chars;console->gain=100;
        console->mode=config.device.mode;
        if(q9ioman_register_backend(&s->manager,console->name,&console->backend,console)) goto invalid;
        binding->descriptor=descriptor;
        binding->manager=manager;
        binding->driver=driver;
        if(!++s->next_handle) ++s->next_handle;
        binding->handle=s->next_handle;
        console->attached=1;
        if(slot>=s->console_count) s->console_count=slot+1;
    } else if(kind==2) {
        struct q9a_pipe_descriptor config;
        if(s->pipe_attached || !q9a_pipe_descriptor_parse(&descriptor,&config)) goto invalid;
        if(deps->link_module(deps->module_context,config.manager,13,&manager) ||
           !callable(&manager,(uintptr_t)manager.image+manager.entry)) goto invalid;
        void *state=deps->allocate(Q9_PIPE_STATE_SIZE);if(!state) goto invalid;
        struct q9_pipe_services services={deps->allocate,deps->release};
        struct q9_pipe_ops ops={0};q9_pipe_init_fn init=(q9_pipe_init_fn)(uintptr_t)(manager.image+manager.entry);
        if(init(state,Q9_PIPE_STATE_SIZE,config.capacity,&services,&ops) || ops.abi!=Q9_PIPE_ABI ||
           !callable(&manager,(uintptr_t)ops.open) || !callable(&manager,(uintptr_t)ops.reference) ||
           !callable(&manager,(uintptr_t)ops.close) || !callable(&manager,(uintptr_t)ops.remove) ||
           !callable(&manager,(uintptr_t)ops.submit) || !callable(&manager,(uintptr_t)ops.cancel) ||
           !callable(&manager,(uintptr_t)ops.poll) || !callable(&manager,(uintptr_t)ops.status) ||
           !callable(&manager,(uintptr_t)ops.notification) || !callable(&manager,(uintptr_t)ops.exit) ||
           !callable(&manager,(uintptr_t)ops.info)) {
            deps->release(state,Q9_PIPE_STATE_SIZE);goto invalid;
        }
        memcpy(s->pipe_name,name,i+1);
        if(q9ioman_register_backend(&s->manager,s->pipe_name,&s->pipe_backend,s)) {
            deps->release(state,Q9_PIPE_STATE_SIZE);goto invalid;
        }
        s->pipe_state=state;s->pipe=ops;s->pipe_attached=1;
    } else if(kind==1 || kind==0x8001) {
        struct q9a_block_descriptor config={0};
        if(!q9a_local_descriptor_parse(&descriptor,&config,kind)) goto invalid;
        if(attach_local(s,name,&config,&manager)) goto invalid;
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
            return 0;
        }
        unsigned int slot;
        for(slot=0;slot<s->remote_count && s->remotes[slot].attached;slot++) { }
        if(slot==s->remote_count) goto invalid;
        struct remote_device *r=&s->remotes[slot];
        if(deps->link_module(deps->module_context,config.manager,13,&manager) ||
            deps->link_module(deps->module_context,config.driver,14,&driver)) goto invalid;
        if(!callable(&manager,(uintptr_t)manager.image+manager.entry) || !callable(&driver,(uintptr_t)driver.image+driver.entry)) goto invalid;
        if(!deps->remote_state) { deps->remote_size=Q9A_RFM_STATE_SIZE;deps->remote_state=deps->allocate(s->remote_count*deps->remote_size); }
        if(!deps->transport_state) { deps->transport_size=Q9A_DWIO_STATE_SIZE;deps->transport_state=deps->allocate(s->remote_count*deps->transport_size); }
        if(!deps->remote_state || !deps->transport_state) goto invalid;
        void *transport_state=(unsigned char *)deps->transport_state+slot*deps->transport_size;
        r->manager_state=(unsigned char *)deps->remote_state+slot*deps->remote_size;
        q9a_dwio_init init_driver=(q9a_dwio_init)(uintptr_t)(driver.image+driver.entry);
        struct q9a_dwio_ops transport;
        if(init_driver(transport_state,deps->transport_size,&config.device,&transport) || transport.abi!=Q9A_DWIO_ABI ||
            transport.state!=transport_state || !callable(&driver,(uintptr_t)transport.begin) ||
            !callable(&driver,(uintptr_t)transport.read) || !callable(&driver,(uintptr_t)transport.write) ||
            !callable(&driver,(uintptr_t)transport.abort) || !callable(&driver,(uintptr_t)transport.writev)) goto invalid;
        struct q9a_rfm_config rfm_config={0};
        rfm_config.switch_fiber=deps->switch_fiber;rfm_config.counter=deps->counter;
        for(i=0;name[i];i++) rfm_config.device[i]=name[i];
        for(i=0;config.root[i];i++) rfm_config.root[i]=config.root[i];
        q9a_rfm_init init_manager=(q9a_rfm_init)(uintptr_t)(manager.image+manager.entry);
        if(init_manager(r->manager_state,deps->remote_size,&transport,&rfm_config,&r->ops) || r->ops.abi!=Q9A_RFM_ABI ||
            !callable(&manager,(uintptr_t)r->ops.descriptor) || !callable(&manager,(uintptr_t)r->ops.mkdir) || !callable(&manager,(uintptr_t)r->ops.setstat) ||
            !callable(&manager,(uintptr_t)r->ops.open) || !callable(&manager,(uintptr_t)r->ops.read) ||
            !callable(&manager,(uintptr_t)r->ops.remove) || !callable(&manager,(uintptr_t)r->ops.write) || !callable(&manager,(uintptr_t)r->ops.readln) || !callable(&manager,(uintptr_t)r->ops.seek) ||
            !callable(&manager,(uintptr_t)r->ops.status) || !callable(&manager,(uintptr_t)r->ops.info) || !callable(&manager,(uintptr_t)r->ops.close) || !callable(&manager,(uintptr_t)r->ops.submit) ||
            !callable(&manager,(uintptr_t)r->ops.cancel) || !callable(&manager,(uintptr_t)r->ops.poll) ||
            !callable(&manager,(uintptr_t)r->ops.interrupt)) goto invalid;
        for(i=0;name[i];i++) r->name[i]=name[i]; r->name[i]=0;
        for(i=0;config.manager[i] && i<sizeof(r->manager)-1;i++) r->manager[i]=config.manager[i]; r->manager[i]=0;
        for(i=0;config.driver[i] && i<sizeof(r->driver)-1;i++) r->driver[i]=config.driver[i]; r->driver[i]=0;
        r->port=config.device.port;
        if(q9ioman_register_backend(&s->manager,r->name,&r->backend,r)) goto invalid;
        r->mode=config.device.mode; r->attached=1;
    } else goto invalid;
    return 0;
invalid:
    if(building) release_console(s,building);
    if(driver.image) deps->unlink_module(deps->module_context,&driver);
    if(manager.image) deps->unlink_module(deps->module_context,&manager);
    deps->unlink_module(deps->module_context,&descriptor); return -205;
}

/* Persistent SCF attachments are separate from local path references.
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
        return -221;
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
    struct console_device *c=console_named(s,name);
    for(unsigned i=0;!c && i<s->console_count;i++)
        if(s->consoles[i].attached && same_text(s->consoles[i].alias,name)) c=&s->consoles[i];
    if(r->argument==Q9A_ATTACH_LOOKUP)
        return c && c->binding->holds ? (int64_t)c->binding->handle : -221;
    if(!c) {
        int error=attach_for_open(s,name,name,1);
        if(error) return error;
        c=console_named(s,name);
        if(!c) return -208;
    }
    if(c->binding->holds==UINT32_MAX) return -250;
    if(!c->binding->holds || r->argument!=Q9A_ATTACH_ENSURE) ++c->binding->holds;
    return c->binding->handle;
}
