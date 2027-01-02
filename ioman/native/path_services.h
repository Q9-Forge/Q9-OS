#include "../../include/q9errno.h"
/* Pathname resolution, directory snapshots and native path services. */
static int attach_device(struct state *, const char *);
static int same_device(const char *, const char *);
/* The kernel supplies the descriptor view. Inspect only existing routes:
 * listing an idle device must never attach it or run a selector. */
static int report_device(struct state *s,const struct q9a_io_request *r)
{
    const struct q9a_module_view *v=(const void *)(uintptr_t)r->argument;
    struct q9a_device_info *out=(void *)(uintptr_t)r->buffer;
    if (!v || !out || r->count!=sizeof(*out)) return -225;
    memset(out,0,sizeof(*out));
    if (!v->image || v->size>UINT32_MAX || v->size<92 || v->name>=v->size-4 ||
        !q9a_desc_range(v->entry,72,v->name)) return -205;
    const uint8_t *c=v->image+v->entry;
    out->name[0]='/';
    if (!q9a_desc_name(out->name+1,v->image,v->name,v->name,v->size-4) ||
        !q9a_desc_name(out->manager,v->image,q9a_read32(c+16),v->entry+72,v->name)) return -205;
    unsigned kind=q9a_read16(c+12);
    if (kind!=2 && !q9a_desc_name(out->driver,v->image,q9a_read32(c+20),v->entry+72,v->name))
        return -205;
    out->selector=kind==0 && q9a_read32(c+32)!=0;
    for (unsigned i=0;i<Q9IOMAN_BACKEND_CAPACITY;i++) {
        const char *prefix=s->manager.backends[i].prefix;
        if (prefix && same_text(prefix,out->name)) { out->active=1; break; }
    }
    struct console_device *console=console_named(s,out->name);
    if (console) out->attachments=console->binding->holds;
    for (unsigned i=0;i<s->manager.capacity;i++) {
        const char *prefix=s->paths[i].route_prefix;
        if (prefix && s->references[i+1] && same_text(prefix,out->name)) {
            out->paths++;
            out->references+=s->references[i+1];
        }
    }
    return 0;
}

/* Inspect the live path table without opening, seeking or reading a device.
 * One PID and a bit per local path keep owner enumeration bounded. */
static int report_path(struct state *s,struct process_paths *caller,const struct q9a_io_request *r)
{
    struct q9a_path_info *out=(void *)(uintptr_t)r->buffer;
    unsigned kind=(uint32_t)r->argument, after=r->argument>>32;
    if (!out || r->count!=sizeof(*out) || kind>Q9A_PATH_LOCAL ||
        (kind!=Q9A_PATH_DETAIL && after) || r->path>UINT32_MAX) return -225;
    unsigned system=r->path;
    if (kind==Q9A_PATH_LOCAL) {
        if (system>=32) return -201;
        system=caller->paths[system];
    } else if (kind==Q9A_PATH_NEXT) {
        if (system>s->manager.capacity) return -225;
        do {
            if (system==s->manager.capacity) return 0;
            ++system;
        } while (!s->references[system]);
    }
    if (!system || system>s->manager.capacity || !s->references[system]) return -201;
    const Q9IOMAN_Path *path=&s->paths[system-1];
    memset(out,0,sizeof(*out));
    out->system=system;
    out->references=s->references[system];
    out->mode=path->access_mode;
    const char *name=path->route_prefix;
    for (unsigned i=0;name && i<sizeof(out->device)-1 && name[i];++i) out->device[i]=name[i];
    if (kind!=Q9A_PATH_DETAIL) return system;
    for (unsigned i=after;i<s->process_capacity;i++) {
        const struct process_paths *owner=s->processes[i];
        if (!owner) continue;
        for (unsigned j=0;j<32;j++)
            if (owner->paths[j]==system) out->locals|=UINT32_C(1)<<j;
        if (!out->locals) continue;
        out->pid=owner->pid;
        const char *program=s->deps.program ? s->deps.program(owner->pid) : 0;
        for (unsigned j=0;program && j<sizeof(out->program)-1 && program[j];++j)
            out->program[j]=program[j];
        break;
    }
    if (!out->pid) return 0;
    struct console_device *console=console_for_backend(s,path->backend);
    if (console) {
        struct q9a_scf_path_options options;
        int rc=console->binding->ops.getstat(console->manager_state,path->backend_path,
                                             Q9A_SS_PATHOPT,&options,sizeof options);
        if (rc<0) return rc;
        q9_path_scf(out, &options);
    }
    return system;
}

#include "../../include/q9perr.h"
static int64_t dispatch(void *ctx, const struct q9a_io_request *r)
{
    struct state *s = ctx; struct process_paths *p = find(s, r->pid);
    char text[Q9_PERR_MAX];
    struct q9a_io_request line;
    if (r->service == Q9A_I_SETSTT && r->argument == Q9A_SS_PERR) {
        if (!r->buffer || r->count != sizeof(uint32_t)) return -225;
        line = *r;
        line.service = Q9A_I_WRITLN;
        line.count = q9_error_line(text, q9a_read32((const uint8_t *)(uintptr_t)r->buffer));
        line.buffer = (uintptr_t)text;
        r = &line;
    }
    s->caller=p;s->token=r->token;
    if (!p) return -201;
    s->error = 0; s->buffer = (void *)(uintptr_t)r->buffer;
    if(r->service==Q9A_I_ATTACH || r->service==Q9A_I_DETACH) return device_reference(s,r);
    if(r->service==Q9A_PATH_REPORT) return report_path(s,p,r);
    if(r->service==Q9A_DEVICE) return report_device(s,r);
    if(r->service==Q9A_ALIAS)
        return -(int)alias_define(&s->path_aliases,s->buffer,(const char *)(uintptr_t)r->argument,
                                  s->deps.allocate,s->deps.release);
    if(r->service==Q9A_RDALST) return alias_read(s->path_aliases,s->buffer,r->count);
    if(r->service==Q9A_DIRECTORIES) {
        if(!s->buffer || r->count!=sizeof(struct q9a_directories)) return -225;
        struct q9a_directories *out=s->buffer;memset(out,0,sizeof(*out));
        memcpy(out->data,p->directories[0]->text,p->directories[0]->length+1);
        memcpy(out->execution,p->directories[1]->text,p->directories[1]->length+1);return 0;
    }
    if (r->service==Q9A_I_MAKDIR) {
        if ((r->argument&~UINT64_C(7)) || (r->count&~UINT64_C(0x8777))) return -Q9_ERR_BMODE;
        char name[256];
        int error=resolve_path(s,name,r->argument&Q9A_MODE_EXEC?p->directories[1]->text:p->directories[0]->text,
                          (const char *)(uintptr_t)r->buffer);
        if (error) return error;
        if ((error=attach_device(s,name))) return error;
        struct remote_device *drive=remote_named(s,name);
        if (!drive || !(drive->mode&2)) return -Q9_ERR_BMODE;
        return remote_path_job(drive,Q9R_MKDIR,name,0,(uint32_t)r->count);
    }
    if (r->service == Q9A_I_DELETE) {
        if (r->argument & ~(uint64_t)(7U|Q9A_MODE_DIR)) return -Q9_ERR_BMODE;
        char name[256];
        int error = resolve_path(s,name, r->argument & Q9A_MODE_EXEC ? p->directories[1]->text : p->directories[0]->text,
                            (const char *)(uintptr_t)r->buffer);
        if (error) return error;
        if ((error = attach_device(s, name))) return error;
        if(s->pipe_attached && same_device(s->pipe_name,name)) {
            unsigned i=0;while(s->pipe_name[i]) i++;
            return s->pipe.remove(s->pipe_state,name[i]=='/'?name+i+1:"");
        }
        struct remote_device *drive = remote_named(s, name);
        if (!drive || !(drive->mode & 2)) return -Q9_ERR_BMODE;
        return remote_path_job(drive,Q9R_REMOVE,name,(unsigned int)r->argument,0);
    }
    if(r->service==Q9A_I_CHDIR) {
        /* Accept read/write access bits from chd. Only EXEC selects the directory. */
        if(r->argument & ~UINT64_C(7)) return -Q9_ERR_BMODE;
        unsigned int which=(r->argument&Q9A_MODE_EXEC)?1:0;
        if(p->chdir_name && p->chdir_token!=r->token) return -250;
        if(!p->chdir_name) {
            char name[256];
            int error=resolve_path(s,name,p->directories[which]->text,(const char *)(uintptr_t)r->buffer);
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
        unsigned local = q9_free_path(process_table(p));
        if (local == 32) return -200;
        uint16_t system;
        if (r->service == Q9A_I_DUP) {
            if(p->pending && p->pending->operation==Q9R_CLOSE) return -250;
            uint32_t id = q9_system_path(process_table(p),r->path);
            int error = q9_retain_slot(process_table(p),local,id,s,retain_path);
            return error ? -error : (int)local;
        } else {
            uint64_t allowed = 3 | Q9A_MODE_EXEC | Q9A_MODE_SHARE | (r->service == Q9A_I_CREATE ?
                Q9A_MODE_EXCL | Q9A_MODE_APPEND | Q9A_MODE_SIZE : Q9A_MODE_DIR);
            if (r->argument & ~allowed) return -Q9_ERR_BMODE;
            if (r->service==Q9A_I_CREATE && (r->count&~UINT64_C(0x777))) return -Q9_ERR_BMODE;
            char name[256];
            int error=resolve_path(s,name,r->argument & Q9A_MODE_EXEC ? p->directories[1]->text : p->directories[0]->text,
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
    if (!q9_system_path(process_table(p),r->path)) return -201;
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
    if (op == Q9IOMAN_OP_SET_STATUS && !is_pipe(s,system) && s->reader[system] && s->reader[system] != p->pid) return -250;
    int reading = op == Q9IOMAN_OP_READ || op == Q9IOMAN_OP_READ_LINE;
    if (reading && !is_pipe(s,system) && s->reader[system] && s->reader[system] != p->pid) return Q9A_IO_AGAIN;
    Q9IOMAN_Result result;
    s->retain_read = 0;
    Q9IOMAN_Status code = q9ioman_operate(&s->manager, p->paths[r->path], op, (uint32_t)arg, (uint32_t)r->count, 0, &result);
    if (s->retain_read) s->reader[system] = p->pid;
    else if ((reading || (op == Q9IOMAN_OP_SET_STATUS && !code)) && !is_pipe(s,system)) s->reader[system] = s->error == Q9A_IO_AGAIN ? p->pid : 0;
    if (reading && s->error != Q9A_IO_AGAIN && console_for_backend(s,s->paths[system-1].backend)) {
        p->read_at = ++s->births;
        p->read_path = system;
    }
    if (code) return s->error ? s->error : -(int)q9ioman_status_to_error(code);
    if (reading && r->count && !result.transferred) return -211;
    return op == Q9IOMAN_OP_GET_STATUS ? result.value : result.transferred;
}
