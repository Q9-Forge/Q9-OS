/* Native device adapters for the attachment transaction in ioman/core. */
static void unlink_attachment(const struct q9a_io_dependencies *deps,
                              struct attachment_modules *modules)
{
    if(modules->driver.image) deps->unlink_module(deps->module_context,&modules->driver);
    if(modules->manager.image) deps->unlink_module(deps->module_context,&modules->manager);
    if(modules->descriptor.image) deps->unlink_module(deps->module_context,&modules->descriptor);
}

static unsigned attachment_name_size(const char *name)
{
    unsigned size=1;
    while(*name++) ++size;
    return size;
}

static unsigned next_attachment_handle(struct state *s)
{
    if(!++s->next_handle) ++s->next_handle;
    return s->next_handle;
}

struct console_attachment {
    struct state *state;
    const char *name;
    const struct q9a_descriptor *config;
    struct attachment_modules modules;
    struct console_device *device;
    unsigned slot;
};

static int console_attach_prepare(void *context)
{
    struct console_attachment *a=context;
    struct state *s=a->state;
    struct q9a_io_dependencies *deps=&s->deps;
    const struct q9a_descriptor *config=a->config;
    struct attachment_modules *m=&a->modules;
    unsigned slot;
    for(slot=0;slot<CONSOLES && s->consoles[slot].attached;++slot) {}
    if(slot==CONSOLES) return -Q9_ERR_BMODE;
    if(q9_attachment_link_pair(attachment_link,deps,config->manager,&m->manager,
                               config->driver,&m->driver) ||
       !callable(&m->manager,(uintptr_t)m->manager.image+m->manager.entry) ||
       !callable(&m->driver,(uintptr_t)m->driver.image+m->driver.entry)) return -Q9_ERR_BMODE;
    a->device=&s->consoles[slot];
    a->slot=slot;
    struct console_device *c=a->device;
    c->binding=deps->allocate(sizeof(*c->binding));
    if(!c->binding) return -Q9_ERR_BMODE;
    memset(c->binding,0,sizeof(*c->binding));
    c->driver_size=Q9A_CHAR_STATE_SIZE;
    c->driver_state=deps->allocate(c->driver_size);
    c->manager_state=deps->allocate(Q9A_SCF_STATE_SIZE);
    return c->driver_state && c->manager_state ? 0 : -Q9_ERR_BMODE;
}

static int console_attach_start(void *context)
{
    struct console_attachment *a=context;
    struct state *s=a->state;
    struct console_device *c=a->device;
    struct console_binding *b=c->binding;
    const struct q9a_io_dependencies *deps=&s->deps;
    const struct q9a_descriptor *config=a->config;
    struct q9a_module_view *driver=&a->modules.driver, *manager=&a->modules.manager;
    q9a_char_init init_driver=(q9a_char_init)(uintptr_t)(driver->image+driver->entry);
    void (*terminate)(void *)=0;
    struct q9a_device_environment environment={&a->modules.descriptor,s,native_acquire,native_quiesce,
        deps->services,deps->boot_context,c->alias,0,0,0,&c->session,&terminate,
        deps->allocate,deps->release};
    struct q9a_char_ops *chars=&c->chars;
    int error=init_driver(c->driver_state,c->driver_size,&config->device,chars,&environment);
    if(terminate && callable(driver,(uintptr_t)terminate)) b->terminate=terminate;
    if(error || (terminate && !b->terminate) || chars->abi!=Q9A_IO_ABI ||
       chars->state!=c->driver_state || !callable(driver,(uintptr_t)chars->read) ||
       !callable(driver,(uintptr_t)chars->write) ||
       (c->session && !callable(driver,(uintptr_t)c->session)) ||
       (chars->control && !callable(driver,(uintptr_t)chars->control)) ||
       (chars->get_status && !callable(driver,(uintptr_t)chars->get_status)) ||
#ifdef Q9_CHAR_HAS_SET_STATUS
       (chars->set_status && !callable(driver,(uintptr_t)chars->set_status)) ||
#endif
       (chars->accepts && !callable(driver,(uintptr_t)chars->accepts)) ||
       (chars->write_span && !callable(driver,(uintptr_t)chars->write_span))) return -Q9_ERR_BMODE;
    q9a_scf_init init_manager=(q9a_scf_init)(uintptr_t)(manager->image+manager->entry);
    struct q9a_file_ops *ops=&b->ops;
    if(init_manager(c->manager_state,Q9A_SCF_STATE_SIZE,chars,&config->path,&config->unit,ops) ||
       ops->abi!=Q9A_IO_ABI || !callable(manager,(uintptr_t)ops->open) ||
       !callable(manager,(uintptr_t)ops->read) || !callable(manager,(uintptr_t)ops->write) ||
       !callable(manager,(uintptr_t)ops->close) || !callable(manager,(uintptr_t)ops->getstat) ||
       !callable(manager,(uintptr_t)ops->cancel) || !callable(manager,(uintptr_t)ops->setstat))
        return -Q9_ERR_BMODE;
    memcpy(c->name,a->name,attachment_name_size(a->name));
    c->gain=100;
    c->mode=config->device.mode;
    return q9ioman_register_backend(&s->manager,c->name,&c->backend,c) ? -Q9_ERR_BMODE : 0;
}

static void console_attach_publish(void *context)
{
    struct console_attachment *a=context;
    struct state *s=a->state;
    struct console_device *c=a->device;
    struct console_binding *b=c->binding;
    b->descriptor=a->modules.descriptor;
    b->manager=a->modules.manager;
    b->driver=a->modules.driver;
    b->handle=next_attachment_handle(s);
    c->attached=1;
    if(a->slot>=s->console_count) s->console_count=a->slot+1;
}

static void console_attach_discard(void *context)
{
    struct console_attachment *a=context;
    struct console_device *c=a->device;
    if(c) {
        if(c->binding && c->binding->terminate) c->binding->terminate(c->driver_state);
        release_console(a->state,c);
    }
    unlink_attachment(&a->state->deps,&a->modules);
}

static int attach_console(struct state *s,const char *name,struct q9a_module_view *descriptor,
                          const struct q9a_descriptor *config)
{
    static const struct q9_attachment_ops ops={
        console_attach_prepare,console_attach_start,console_attach_publish,console_attach_discard
    };
    struct console_attachment a={.state=s,.name=name,.config=config,.modules.descriptor=*descriptor};
    *descriptor=(struct q9a_module_view){0};
    return q9_attachment_start(&ops,&a);
}

struct pipe_attachment {
    struct state *state;
    const char *name;
    struct attachment_modules modules;
    const struct q9a_pipe_descriptor *config;
    void *storage;
    struct q9_pipe_ops ops;
};

static int pipe_attach_prepare(void *context)
{
    struct pipe_attachment *a=context;
    struct q9a_io_dependencies *deps=&a->state->deps;
    struct q9a_module_view *m=&a->modules.manager;
    if(q9_attachment_link_pair(attachment_link,deps,a->config->manager,m,0,0) ||
       !callable(m,(uintptr_t)m->image+m->entry)) return -Q9_ERR_BMODE;
    a->storage=deps->allocate(Q9_PIPE_STATE_SIZE);
    return a->storage ? 0 : -Q9_ERR_BMODE;
}

static int pipe_attach_start(void *context)
{
    struct pipe_attachment *a=context;
    struct state *s=a->state;
    struct q9a_module_view *m=&a->modules.manager;
    struct q9_pipe_services services={s->deps.allocate,s->deps.release};
    q9_pipe_init_fn init=(q9_pipe_init_fn)(uintptr_t)(m->image+m->entry);
    struct q9_pipe_ops *p=&a->ops;
    int error=init(a->storage,Q9_PIPE_STATE_SIZE,a->config->capacity|Q9_PIPE_WANT_DISCARD,&services,p);
    /* Older PIPEMAN rejects the extension flag before allocating anything. */
    if(error==-Q9_ERR_PARAM)
        error=init(a->storage,Q9_PIPE_STATE_SIZE,a->config->capacity,&services,p);
    if(error || p->abi!=Q9_PIPE_ABI ||
       !callable(m,(uintptr_t)p->open) || !callable(m,(uintptr_t)p->reference) ||
       !callable(m,(uintptr_t)p->close) || !callable(m,(uintptr_t)p->remove) ||
       !callable(m,(uintptr_t)p->submit) || !callable(m,(uintptr_t)p->cancel) ||
       !callable(m,(uintptr_t)p->poll) || !callable(m,(uintptr_t)p->status) ||
       !callable(m,(uintptr_t)p->notification) || !callable(m,(uintptr_t)p->exit) ||
       !callable(m,(uintptr_t)p->info) ||
       (p->discard_unused && !callable(m,(uintptr_t)p->discard_unused))) return -Q9_ERR_BMODE;
    memcpy(s->pipe_name,a->name,attachment_name_size(a->name));
    return q9ioman_register_backend(&s->manager,s->pipe_name,&s->pipe_backend,s) ? -Q9_ERR_BMODE : 0;
}

static void pipe_attach_publish(void *context)
{
    struct pipe_attachment *a=context;
    struct state *s=a->state;
    s->pipe=a->ops;
    s->pipe_modules=a->modules;
    s->pipe_state=a->storage;
    s->pipe_handle=next_attachment_handle(s);
    s->pipe_attached=1;
}

static void pipe_attach_discard(void *context)
{
    struct pipe_attachment *a=context;
    const struct q9a_io_dependencies *deps=&a->state->deps;
    if(a->storage) deps->release(a->storage,Q9_PIPE_STATE_SIZE);
    unlink_attachment(deps,&a->modules);
}

static int attach_pipe(struct state *s,const char *name,struct q9a_module_view *descriptor,
                       const struct q9a_pipe_descriptor *config)
{
    static const struct q9_attachment_ops ops={
        pipe_attach_prepare,pipe_attach_start,pipe_attach_publish,pipe_attach_discard
    };
    struct pipe_attachment a={.state=s,.name=name,.modules.descriptor=*descriptor,
        .config=config};
    *descriptor=(struct q9a_module_view){0};
    return q9_attachment_start(&ops,&a);
}



static int remote_attach_prepare(void *context)
{
    struct remote_attachment *a=context;
    struct state *s=a->state;
    struct q9a_io_dependencies *deps=&s->deps;
    const struct q9a_remote_descriptor *config=a->config;
    struct attachment_modules *m=&a->modules;
    if(q9_attachment_link_pair(attachment_link,deps,config->manager,&m->manager,
                               config->driver,&m->driver) ||
       !callable(&m->manager,(uintptr_t)m->manager.image+m->manager.entry) ||
       !callable(&m->driver,(uintptr_t)m->driver.image+m->driver.entry)) return -Q9_ERR_BMODE;
    return reserve_remote(a);
}

static int remote_attach_start(void *context)
{
    struct remote_attachment *a=context;
    struct state *s=a->state;
    const struct q9a_io_dependencies *deps=&s->deps;
    const struct q9a_remote_descriptor *config=a->config;
    struct remote_device *r=a->device;
    struct q9a_module_view *driver=&a->modules.driver, *manager=&a->modules.manager;
    q9a_dwio_init init_driver=(q9a_dwio_init)(uintptr_t)(driver->image+driver->entry);
    struct q9a_dwio_ops transport={0};
    struct q9a_device_config device=config->device;
    device.mode|=Q9A_DWIO_WANT_STOP;
    int error=init_driver(r->transport_state,a->transport_size,&device,&transport);
    if(transport.state==r->transport_state && transport.abort &&
       callable(driver,(uintptr_t)transport.abort)) r->abort_transport=transport.abort;
    if(error || transport.abi!=Q9A_DWIO_ABI || !r->abort_transport ||
       !callable(driver,(uintptr_t)transport.begin) || !callable(driver,(uintptr_t)transport.read) ||
       !callable(driver,(uintptr_t)transport.write) || !callable(driver,(uintptr_t)transport.writev) ||
       (transport.stop && !callable(driver,(uintptr_t)transport.stop)))
        return -Q9_ERR_BMODE;
    r->stop_transport=transport.stop;
    struct q9a_rfm_config rfm={.switch_fiber=deps->switch_fiber,.counter=deps->counter};
    memcpy(rfm.device,r->name,sizeof(rfm.device));
    memcpy(rfm.root,config->root,sizeof(rfm.root));
    q9a_rfm_init init_manager=(q9a_rfm_init)(uintptr_t)(manager->image+manager->entry);
    struct q9a_rfm_ops *p=&r->ops;
    if(init_manager(r->manager_state,a->manager_size,&transport,&rfm,p) || p->abi!=Q9A_RFM_ABI ||
       !callable(manager,(uintptr_t)p->descriptor) || !callable(manager,(uintptr_t)p->mkdir) ||
       !callable(manager,(uintptr_t)p->setstat) || !callable(manager,(uintptr_t)p->open) ||
       !callable(manager,(uintptr_t)p->read) || !callable(manager,(uintptr_t)p->remove) ||
       !callable(manager,(uintptr_t)p->write) || !callable(manager,(uintptr_t)p->readln) ||
       !callable(manager,(uintptr_t)p->seek) || !callable(manager,(uintptr_t)p->status) ||
       !callable(manager,(uintptr_t)p->info) || !callable(manager,(uintptr_t)p->close) ||
       !callable(manager,(uintptr_t)p->submit) || !callable(manager,(uintptr_t)p->cancel) ||
       !callable(manager,(uintptr_t)p->poll) || !callable(manager,(uintptr_t)p->interrupt))
        return -Q9_ERR_BMODE;
    return register_route(s,r->name,r);
}

static void remote_attach_publish(void *context)
{
    struct remote_attachment *a=context;
    struct remote_device *r=a->device;
    const struct q9a_remote_descriptor *config=a->config;
    memcpy(r->manager,config->manager,sizeof(r->manager));
    memcpy(r->driver,config->driver,sizeof(r->driver));
    r->port=config->device.port;
    r->mode=config->device.mode;
    r->modules=a->modules;
    r->handle=next_attachment_handle(a->state);
    publish_remote(a->state,r);
}

static void remote_attach_discard(void *context)
{
    struct remote_attachment *a=context;
    if(a->device) release_remote(a->state,a->device);
    unlink_attachment(&a->state->deps,&a->modules);
}

static int attach_remote(struct state *s,const char *name,struct q9a_module_view *descriptor,
                         const struct q9a_remote_descriptor *config)
{
    static const struct q9_attachment_ops ops={
        remote_attach_prepare,remote_attach_start,remote_attach_publish,remote_attach_discard
    };
    struct remote_attachment a={.state=s,.name=name,.config=config,.modules.descriptor=*descriptor};
    *descriptor=(struct q9a_module_view){0};
    return q9_attachment_start(&ops,&a);
}
