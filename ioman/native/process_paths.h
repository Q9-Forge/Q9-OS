static struct q9_paths process_table(struct process_paths *p)
{
    return (struct q9_paths){p->paths,0,32,0};
}

static int retain_path(void *ctx,uint32_t system)
{
    struct state *s=ctx;
    s->references[system]++;
    pipe_reference(s,system,1);
    return 0;
}

/* Per-process path ownership, inheritance, cancellation and cleanup. */
static struct path_name *new_path_name(struct state *s,const char *name)
{
    unsigned int length=0;while(name[length]) length++;
    struct path_name *p=s->deps.allocate(sizeof(*p)+length+1);
    if(p) { p->references=1;p->length=length;memcpy(p->text,name,length+1); }
    return p;
}
static void release_path_name(struct state *s,struct path_name *p)
{ if(p && !--p->references) s->deps.release(p,sizeof(*p)+p->length+1); }
static void clear_chdir_name(struct state *s,struct process_paths *p)
{ release_path_name(s,p->chdir_name);p->chdir_name=0;p->chdir_token=0; }
static struct process_paths *find(struct state *s, uint32_t pid)
{
    return pid && pid<=s->process_capacity?s->processes[pid-1]:0;
}
static int close_local(struct state *s, struct process_paths *p, unsigned int local)
{
    uint16_t system = p->paths[local];
    if (!system) return -201;
    if(!s->exiting && remote_of(s,s->paths[system-1].backend) && p->pending && p->pending->token!=s->token) return -250;
    if(s->reader[system]==p->pid) {
        s->reader[system]=0;
        Q9IOMAN_Path *path=&s->paths[system-1];
        struct console_device *console=console_for_backend(s,path->backend);
        if(console) console->binding->ops.cancel(console->manager_state,path->backend_path);
    }
    if(s->references[system]>1) {
        pipe_reference(s,system,-1);p->paths[local]=0;s->references[system]--;return 0;
    }
    s->error=0;
    Q9IOMAN_Status code=close_system(s,system);
    if(code) return s->error?s->error:-(int)q9ioman_status_to_error(code);
    p->paths[local]=0;s->references[system]=0;
    return s->error;
}
static void cancel_reads(void *ctx, uint32_t pid)
{
    struct state *s = ctx;
    struct process_paths *p=find(s,pid);
    if(p) {
        cancel_pipe(s,p);cancel_remote(s,p);
        clear_chdir_name(s,p);
        if(p->chdir_system) {
            unsigned int old=s->exiting;s->exiting=1;
            (void)close_system(s,p->chdir_system);p->chdir_system=0;s->exiting=old;
        }
    }
    for (unsigned int i = 1; i <= PATHS; i++) if (s->reader[i] == pid) {
        s->reader[i] = 0;
        Q9IOMAN_Path *path = &s->paths[i-1];
        struct console_device *console=console_for_backend(s,path->backend);
        if(console) console->binding->ops.cancel(console->manager_state,path->backend_path);
    }
}
static void exit_process(void *ctx, uint32_t pid)
{
    struct state *s = ctx; struct process_paths *p = find(s, pid);
    if (!p) return;
    cancel_reads(ctx,pid);if(s->pipe_attached) s->pipe.exit(s->pipe_state,pid);s->exiting=1;
    if(p->chdir_system) (void)close_system(s,p->chdir_system);
    for (unsigned int i = 0; i < 32; i++) if (p->paths[i]) (void)close_local(s, p, i);
    s->exiting=0;s->processes[pid-1]=0;
    release_path_name(s,p->directories[0]);release_path_name(s,p->directories[1]);
    s->deps.release(p,sizeof(*p));
}
static int fork_process(void *ctx, uint32_t pid, uint32_t parent, const char *initial_directory, uint32_t inherit_count)
{
    struct state *s = ctx;
    struct process_paths *source = parent ? find(s, parent) : 0, *p = 0;
    if (inherit_count>32 || !pid || pid>UINT16_MAX || find(s, pid) || (parent && !source)) return -225;
    if(pid>s->process_capacity) {
        unsigned int capacity=s->process_capacity?s->process_capacity:16;
        while(capacity<pid) capacity*=2;
        struct process_paths **table=s->deps.allocate(capacity*sizeof(*table));
        if(!table) return -207;
        if(s->processes) {
            memcpy(table,s->processes,s->process_capacity*sizeof(*table));
            s->deps.release(s->processes,s->process_capacity*sizeof(*table));
        }
        s->processes=table; s->process_capacity=capacity;
    }
    p=s->deps.allocate(sizeof(*p));
    if(!p) return -207;
    if(source) {
        for(unsigned int i=0;i<2;i++) { p->directories[i]=source->directories[i];p->directories[i]->references++; }
    } else {
        char name[256];int error=resolve_path(s,name,0,initial_directory);
        if(error) { s->deps.release(p,sizeof(*p));return error; }
        p->directories[0]=new_path_name(s,name);
        if(!p->directories[0]) { s->deps.release(p,sizeof(*p));return -207; }
        p->directories[1]=p->directories[0];p->directories[0]->references++;
    }
    p->born=++s->births;
    if(source) { p->parent=source->born;source->forked=1; }
    p->pid = pid; s->processes[pid-1]=p;
    if (source)
        q9_inherit_paths(process_table(p),process_table(source),inherit_count,s,retain_path);
    /* Capture inherited stdin once, before a shell redirects its own paths
       for a subsequent fork. A write-only redirection conveys no ownership. */
    if(p->paths[0]) {
        struct console_device *c=console_for_backend(s,s->paths[p->paths[0]-1].backend);
        if(c && c->session) p->terminal=(unsigned)(c-s->consoles)+1;
    }
    return 0;
}

static void abandon_path(void *ctx,uint32_t pid,uint32_t path)
{
    struct state *s=ctx;struct process_paths *p=find(s,pid);
    if(!p || path>=32) return;
    unsigned int old=s->exiting;s->exiting=1;(void)close_local(s,p,path);s->exiting=old;
}
