/* SCF-backed system path operations. Included by ioman.c. */
static Q9IOMAN_Status term_open(void *ctx, const char *name, Q9IOMAN_u16 mode, Q9IOMAN_u16 *path)
{
    struct console_device *console=ctx;
    struct state *s=console->owner;
    const char *expected = console->name;
    unsigned int i;
    for (i = 0; expected[i] && expected[i] == name[i]; i++);
    if (expected[i] || name[i]) return status(s, -215);
    if (s->opening_mode & (Q9A_MODE_SHARE | Q9A_MODE_EXEC)) return Q9IOMAN_E_WRONG_MODE;
    if (mode == 0x1000) mode = (uint16_t)console->mode;
    if (!mode || (mode & ~console->mode)) return Q9IOMAN_E_WRONG_MODE;
    for (i = 0; i < PATHS && console->used[i]; i++);
    if (i == PATHS) return Q9IOMAN_E_NO_PATH_SLOTS;
    int n = console->binding->ops.open(console->manager_state, i, mode);
    if (n < 0) return status(s, n);
    console->binding->paths++;
    console->used[i] = 1; *path = (uint16_t)i; return Q9IOMAN_OK;
}
static Q9IOMAN_Status term_close(void *ctx, Q9IOMAN_u16 path)
{
    struct console_device *console=ctx;
    struct state *s=console->owner;
    int n = console->binding->ops.close(console->manager_state, path);
    console->binding->paths--;
    console->used[path] = 0;
    if (n < 0) s->error = n;
    return Q9IOMAN_OK;
}
static Q9IOMAN_Status term_operate(void *ctx, Q9IOMAN_u16 path, Q9IOMAN_Operation op,
    Q9IOMAN_u32 count, Q9IOMAN_u32 arg1, Q9IOMAN_u32 arg2, Q9IOMAN_Result *result)
{
    struct console_device *console=ctx;
    struct state *s=console->owner; int n;
    (void)arg2;
    if (op == Q9IOMAN_OP_READ || op == Q9IOMAN_OP_READ_LINE)
        n = console->binding->ops.read(console->manager_state, path, s->buffer, count, op == Q9IOMAN_OP_READ_LINE);
    else if (op == Q9IOMAN_OP_WRITE || op == Q9IOMAN_OP_WRITE_LINE)
        n = console->binding->ops.write(console->manager_state, path, s->buffer, count, op == Q9IOMAN_OP_WRITE_LINE);
    else if (op==Q9IOMAN_OP_GET_STATUS && (count==Q9A_SS_WSIZE || count==Q9A_SS_READY)) {
        n=console->chars.control?console->chars.control(console->chars.state,count):-208;
        if(count==Q9A_SS_READY) {
            int ahead=console->binding->ops.getstat(console->manager_state,path,Q9A_SCF_AHEAD,0,0);
            if(ahead>0) n=ahead+(n>0?n:0);
        }
        if(n>=0) {result->value=(uint32_t)n;n=0;}
    }
    else if (op == Q9IOMAN_OP_GET_STATUS && count > UINT16_MAX) n = -208; /* internal codes */
    else if (op == Q9IOMAN_OP_GET_STATUS)
        n = console->binding->ops.getstat(console->manager_state, path, count, s->buffer, arg1);
    else if (op == Q9IOMAN_OP_SET_STATUS)
        n = console->binding->ops.setstat(console->manager_state, path, count, s->buffer, arg1);
    else return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    if (n >= 0 && (n & Q9A_IO_MORE)) {
        s->retain_read = 1;
        n &= ~Q9A_IO_MORE;
    }
    if (n >= 0) result->transferred = (uint32_t)n;
    return status(s, n);
}
static struct console_device *console_for_backend(struct state *s,const Q9IOMAN_BackendOps *backend)
{
    for(unsigned int i=0;i<CONSOLES;i++)
        if(s->consoles[i].attached && &s->consoles[i].backend==backend) return &s->consoles[i];
    return 0;
}

/* The core holds route_prefix until close returns. Unregister only once
 * the system path slot is free, never inside the backend close callback. */
static void release_console(struct state *s,struct console_device *c)
{
    struct console_binding *b=c->binding;
    if(c->manager_state) s->deps.release(c->manager_state,Q9A_SCF_STATE_SIZE);
    if(c->driver_state) s->deps.release(c->driver_state,c->driver_size);
    if(b) {
        if(b->driver.image) s->deps.unlink_module(s->deps.module_context,&b->driver);
        if(b->manager.image) s->deps.unlink_module(s->deps.module_context,&b->manager);
        if(b->descriptor.image) s->deps.unlink_module(s->deps.module_context,&b->descriptor);
        s->deps.release(b,sizeof(*b));
    }
    *c=(struct console_device){.owner=s,.backend={.open=term_open,.operate=term_operate,.close=term_close}};
}
static void detach_idle(struct state *s,struct console_device *c)
{
    /* The system diagnostic/control console has a permanent attachment. */
    if(!c || !c->attached || c==s->consoles || c->binding->paths || c->binding->holds) return;
    if(q9ioman_unregister_backend(&s->manager,c->name)) return;
    if(c->binding->terminate) c->binding->terminate(c->driver_state);
    unsigned slot=(unsigned)(c-s->consoles)+1;
    for(unsigned i=0;i<s->process_capacity;i++) {
        struct process_paths *p=s->processes[i];
        if(p && p->terminal==slot) p->terminal=0;
    }
    release_console(s,c);
    while(s->console_count && !s->consoles[s->console_count-1].attached) s->console_count--;
}
static Q9IOMAN_Status close_system(struct state *s,uint16_t system)
{
    struct console_device *c=console_for_backend(s,s->paths[system-1].backend);
    Q9IOMAN_Status code=q9ioman_close(&s->manager,system);
    if(!code) detach_idle(s,c);
    return code;
}
