/* Pathname resolution, directory snapshots and native path services. */
/* Resolve lexically without consulting init or host state. Multi-dot parent
   components clamp at the selected device root; filename case is preserved. */
static int resolve(char out[256], const char *base, const char *input)
{
    unsigned int used=0;
    if(!input || !*input) return -215;
    if(input[0]!='/') {
        if(!base || base[0]!='/') return -215;
        while(base[used]) { if(used>=255) return -215; out[used]=base[used]; used++; }
    }
    const char *p=input;
    while(*p) {
        while(*p=='/') p++;
        if(!*p) break;
        const char *part=p; unsigned int size=0,dots=1;
        while(*p && *p!='/') {
            unsigned char c=(unsigned char)*p++;
            if(c<32 || c>126) return -215;
            if(c!='.') dots=0;
            if(++size>255) return -215;
        }
        if(dots) {
            if(!used) return -215;
            for(unsigned int n=1;n<size;n++) {
                unsigned int slash=used;
                while(slash && out[slash-1]!='/') slash--;
                if(slash>1) used=slash-1;
            }
            continue;
        }
        if(used+size+1>=256) return -215;
        int device=!used;
        out[used++]='/';
        for(unsigned int i=0;i<size;i++) {
            char c=part[i];
            if(device) {
                if(c>='A'&&c<='Z') c+='a'-'A';
                if((c<'a'||c>'z') && (!i||c<'0'||c>'9')) return -215;
            }
            out[used++]=c;
        }
    }
    if(!used) return -215;
    out[used]=0; return 0;
}
static int attach_device(struct state *, const char *);
static int same_device(const char *, const char *);
static int64_t dispatch(void *ctx, const struct q9a_io_request *r)
{
    struct state *s = ctx; struct process_paths *p = find(s, r->pid);
    s->caller=p;s->token=r->token;
    if (!p) return -201;
    s->error = 0; s->buffer = (void *)(uintptr_t)r->buffer;
    if(r->service==Q9A_I_ATTACH || r->service==Q9A_I_DETACH) return device_reference(s,r);
    if(r->service==Q9A_DIRECTORIES) {
        if(!s->buffer || r->count!=sizeof(struct q9a_directories)) return -225;
        struct q9a_directories *out=s->buffer;memset(out,0,sizeof(*out));
        memcpy(out->data,p->directories[0]->text,p->directories[0]->length+1);
        memcpy(out->execution,p->directories[1]->text,p->directories[1]->length+1);return 0;
    }
    if (r->service==Q9A_I_MAKDIR) {
        if ((r->argument&~UINT64_C(7)) || (r->count&~UINT64_C(0x8777))) return -203;
        char name[256];
        int error=resolve(name,r->argument&Q9A_MODE_EXEC?p->directories[1]->text:p->directories[0]->text,
                          (const char *)(uintptr_t)r->buffer);
        if (error) return error;
        if ((error=attach_device(s,name))) return error;
        struct remote_device *drive=remote_named(s,name);
        if (!drive || !(drive->mode&2)) return -203;
        return remote_path_job(drive,Q9R_MKDIR,name,0,(uint32_t)r->count);
    }
    if (r->service == Q9A_I_DELETE) {
        if (r->argument & ~(uint64_t)(7U|Q9A_MODE_DIR)) return -203;
        char name[256];
        int error = resolve(name, r->argument & Q9A_MODE_EXEC ? p->directories[1]->text : p->directories[0]->text,
                            (const char *)(uintptr_t)r->buffer);
        if (error) return error;
        if ((error = attach_device(s, name))) return error;
        if(s->pipe_attached && same_device(s->pipe_name,name)) {
            unsigned i=0;while(s->pipe_name[i]) i++;
            return s->pipe.remove(s->pipe_state,name[i]=='/'?name+i+1:"");
        }
        struct remote_device *drive = remote_named(s, name);
        if (!drive || !(drive->mode & 2)) return -203;
        return remote_path_job(drive,Q9R_REMOVE,name,(unsigned int)r->argument,0);
    }
    if(r->service==Q9A_I_CHDIR) {
        /* Accept read/write access bits from chd. Only EXEC selects the directory. */
        if(r->argument & ~UINT64_C(7)) return -203;
        unsigned int which=(r->argument&Q9A_MODE_EXEC)?1:0;
        if(p->chdir_name && p->chdir_token!=r->token) return -250;
        if(!p->chdir_name) {
            char name[256];
            int error=resolve(name,p->directories[which]->text,(const char *)(uintptr_t)r->buffer);
            if(error) return error;
            if((error=attach_device(s,name))) return error;
            p->chdir_name=new_path_name(s,name);
            if(!p->chdir_name) return -207;
            p->chdir_token=r->token;
        }
        uint16_t system=p->chdir_system;
        Q9IOMAN_Status code;
        if(!system) {
            /* Validate with a read-only directory open, even for Q9_UPDATE. */
            s->opening_mode=1|Q9A_MODE_DIR|(r->argument&Q9A_MODE_EXEC);
            code=q9ioman_open_resolved(&s->manager,p->chdir_name->text,1|Q9A_MODE_DIR,&system);
            if(code) {
                int error=s->error?s->error:-(int)q9ioman_status_to_error(code);
                if(error!=Q9A_IO_AGAIN) clear_chdir_name(s,p);
                return error;
            }
            p->chdir_system=system;
        }
        code=close_system(s,system);
        if(s->error==Q9A_IO_AGAIN) return Q9A_IO_AGAIN;
        p->chdir_system=0;
        if(code || s->error) {
            int error=s->error?s->error:-(int)q9ioman_status_to_error(code);
            clear_chdir_name(s,p);return error;
        }
        release_path_name(s,p->directories[which]);
        p->directories[which]=p->chdir_name;p->chdir_name=0;p->chdir_token=0;
        return 0;
    }
    if (r->service == Q9A_I_CREATE || r->service == Q9A_I_OPEN || r->service == Q9A_I_DUP) {
        unsigned int local;
        for (local = 0; local < 32 && p->paths[local]; local++);
        if (local == 32) return -200;
        uint16_t system;
        if (r->service == Q9A_I_DUP) {
            if(p->pending && p->pending->operation==Q9R_CLOSE) return -250;
            if (r->path >= 32 || !p->paths[r->path]) return -201;
            system = p->paths[r->path];pipe_reference(s,system,1);
        } else {
            uint64_t allowed = 3 | Q9A_MODE_EXEC | Q9A_MODE_SHARE | (r->service == Q9A_I_CREATE ?
                Q9A_MODE_EXCL | Q9A_MODE_APPEND | Q9A_MODE_SIZE : Q9A_MODE_DIR);
            if (r->argument & ~allowed) return -203;
            if (r->service==Q9A_I_CREATE && (r->count&~UINT64_C(0x777))) return -203;
            char name[256];
            int error=resolve(name,r->argument & Q9A_MODE_EXEC ? p->directories[1]->text : p->directories[0]->text,
                              (const char *)(uintptr_t)r->buffer);
            if(error) return error;
            /* Resolve driver aliases before opening so all paths share the
               same SCF reader, options and cancellation bookkeeping. */
            for(unsigned i=0;i<s->console_count;i++) {
                struct console_device *c=&s->consoles[i];
                if(c->alias[0] && same_text(c->alias,name)) {
                    memcpy(name,c->name,sizeof(c->name));break;
                }
            }
            error = attach_for_open(s, name, name,0);
            if (error) return error;
            s->opening_mode = (unsigned int)r->argument & ~(Q9A_MODE_EXCL | Q9A_MODE_APPEND);
            s->create_permissions=(uint32_t)r->count; s->create_size=(uint32_t)r->path;
            s->creating = r->service == Q9A_I_CREATE ? 0x100U | (r->argument & (Q9A_MODE_EXCL | Q9A_MODE_APPEND)) : 0;
            uint16_t core_mode = (uint16_t)(r->argument & 3);
            if (r->argument & Q9A_MODE_EXEC) core_mode |= 1;
            /* The shared 68k core treats literal zero as read/write. A nonzero
               adapter flag preserves native metadata-only access without changing it. */
            if (!core_mode) core_mode = 0x1000;
            Q9IOMAN_Status code = q9ioman_open_resolved(&s->manager, name, core_mode, &system);
            s->creating = 0;
            if (code) detach_idle(s,console_named(s,name));
            if (code) return s->error ? s->error : -(int)q9ioman_status_to_error(code);
        }
        p->paths[local] = system; s->references[system]++; return local;
    }
    if (r->path >= 32 || !p->paths[r->path]) return -201;
    if (r->service == Q9A_I_CLOSE) return close_local(s, p, (unsigned int)r->path);
    Q9IOMAN_Operation op;
    uint64_t arg = r->count;
    switch (r->service) {
    case Q9A_I_READ: op = Q9IOMAN_OP_READ; break;
    case Q9A_I_WRITE: op = Q9IOMAN_OP_WRITE; break;
    case Q9A_I_READLN: op = Q9IOMAN_OP_READ_LINE; break;
    case Q9A_I_WRITLN: op = Q9IOMAN_OP_WRITE_LINE; break;
    case Q9A_I_SEEK: op = Q9IOMAN_OP_SEEK; arg = r->argument; break;
    case Q9A_I_GETSTT: op = Q9IOMAN_OP_GET_STATUS; arg = r->argument; break;
    case Q9A_I_SETSTT: op = Q9IOMAN_OP_SET_STATUS; arg = r->argument; break;
    default: return -208;
    }
    if (arg > UINT32_MAX || r->count > UINT32_MAX) return -225;
    uint16_t system = p->paths[r->path];
    if (op == Q9IOMAN_OP_SET_STATUS && !is_pipe(s,system) && s->reader[system]) return -250;
    int reading = op == Q9IOMAN_OP_READ || op == Q9IOMAN_OP_READ_LINE;
    if (reading && !is_pipe(s,system) && s->reader[system] && s->reader[system] != p->pid) return Q9A_IO_AGAIN;
    Q9IOMAN_Result result;
    Q9IOMAN_Status code = q9ioman_operate(&s->manager, p->paths[r->path], op, (uint32_t)arg, (uint32_t)r->count, 0, &result);
    if (reading && !is_pipe(s,system)) s->reader[system] = s->error == Q9A_IO_AGAIN ? p->pid : 0;
    if (code) return s->error ? s->error : -(int)q9ioman_status_to_error(code);
    if (reading && r->count && !result.transferred) return -211;
    return op == Q9IOMAN_OP_GET_STATUS ? result.value : result.transferred;
}
