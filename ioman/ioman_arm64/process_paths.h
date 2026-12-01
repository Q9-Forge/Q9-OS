/* Per-process path ownership, inheritance, cancellation and cleanup. */
static int resolve(char [256],const char *,const char *);
static struct process_paths *find(struct state *s, uint32_t pid)
{
    return pid && pid<=s->process_capacity?s->processes[pid-1]:0;
}
static int close_local(struct state *s, struct process_paths *p, unsigned int local)
{
    uint16_t system = p->paths[local];
    if (!system) return -201;
    p->paths[local] = 0;
    if (s->reader[system] == p->pid) {
        s->reader[system] = 0;
        Q9IOMAN_Path *path = &s->paths[system-1];
        if (path->backend == &s->term_backend)
            s->deps.console.cancel(s->deps.console_state,path->backend_path);
    }
    if (--s->references[system]) return 0;
    s->error = 0;
    Q9IOMAN_Status code = q9ioman_close(&s->manager, system);
    return s->error ? s->error : code ? -(int)q9ioman_status_to_error(code) : 0;
}
static void cancel_reads(void *ctx, uint32_t pid)
{
    struct state *s = ctx;
    for (unsigned int i = 1; i <= PATHS; i++) if (s->reader[i] == pid) {
        s->reader[i] = 0;
        Q9IOMAN_Path *path = &s->paths[i-1];
        if (path->backend == &s->term_backend)
            s->deps.console.cancel(s->deps.console_state, path->backend_path);
    }
}
static void exit_process(void *ctx, uint32_t pid)
{
    struct state *s = ctx; struct process_paths *p = find(s, pid);
    if (!p) return;
    cancel_reads(ctx, pid);
    for (unsigned int i = 0; i < 32; i++) if (p->paths[i]) (void)close_local(s, p, i);
    s->processes[pid-1]=0;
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
    if(source) memcpy(&p->directories,&source->directories,sizeof(p->directories));
    else {
        int error=resolve(p->directories.data,0,initial_directory);
        if(error) { s->deps.release(p,sizeof(*p)); return error; }
        memcpy(p->directories.execution,p->directories.data,sizeof(p->directories.data));
    }
    p->pid = pid; s->processes[pid-1]=p;
    if (source) {
        for (unsigned int i = 0; i < inherit_count; i++) { p->paths[i] = source->paths[i]; if (p->paths[i]) s->references[p->paths[i]]++; }
    }
    return 0;
}
