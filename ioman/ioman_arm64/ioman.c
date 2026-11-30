/* ARM64 IOMan adapter over Q9's existing CPU-neutral C manager.
 * The core's 32-bit operation arguments carry counts/status, never pointers.
 * Native pointers stay in this synchronous adapter's context. */
#include "abi.h"
#include "io.h"
#include "descriptor.h"
#include "../ioman_68k/q9ioman.h"
/* Freestanding compiler helper for native-width structure copies. */
void *memcpy(void *destination, const void *source, size_t count)
{ unsigned char *d = destination; const unsigned char *s = source; while (count--) *d++ = *s++; return destination; }
void *memset(void *destination, int value, size_t count)
{ unsigned char *d = destination; while (count--) *d++ = (unsigned char)value; return destination; }
#define PATHS 64
#define PROCS 16
struct process_paths { uint32_t pid; uint16_t paths[32]; struct q9a_directories directories; };
struct state {
    Q9IOMAN_Manager manager;
    Q9IOMAN_Path paths[PATHS];
    Q9IOMAN_BackendOps term_backend, remote_backend;
    struct q9a_io_dependencies deps;
    struct process_paths processes[PROCS];
    uint16_t references[PATHS + 1];
    uint32_t reader[PATHS + 1];
    unsigned char remote_used[32], term_used[PATHS];
    void *buffer;
    int error, creating;
    unsigned int opening_mode;
    uint32_t create_permissions, create_size;
    char device_name[33];
    unsigned int device_mode, attached, remote_attached, remote_mode;
    char remote_name[33];
    struct q9a_rfm_ops remote;
};
_Static_assert(sizeof(struct state) <= Q9A_IO_STATE_SIZE, "IOMan state capacity");
static Q9IOMAN_Status status(struct state *s, int n)
{
    if (n >= 0) return Q9IOMAN_OK;
    s->error = n; return Q9IOMAN_E_INVALID_ARGUMENT;
}
static Q9IOMAN_Status term_open(void *ctx, const char *name, Q9IOMAN_u16 mode, Q9IOMAN_u16 *path)
{
    struct state *s = ctx;
    const char *expected = s->device_name;
    unsigned int i;
    for (i = 0; expected[i] && expected[i] == name[i]; i++);
    if (expected[i] || name[i]) return status(s, -215);
    if (s->opening_mode & (Q9A_MODE_SHARE | Q9A_MODE_EXEC)) return Q9IOMAN_E_WRONG_MODE;
    if (mode == 0x1000) mode = (uint16_t)s->device_mode;
    if (!mode || (mode & ~s->device_mode)) return Q9IOMAN_E_WRONG_MODE;
    for (i = 0; i < PATHS && s->term_used[i]; i++);
    if (i == PATHS) return Q9IOMAN_E_NO_PATH_SLOTS;
    int n = s->deps.console.open(s->deps.console_state, i, mode);
    if (n < 0) return status(s, n);
    s->term_used[i] = 1; *path = (uint16_t)i; return Q9IOMAN_OK;
}
static Q9IOMAN_Status term_close(void *ctx, Q9IOMAN_u16 path)
{
    struct state *s = ctx;
    int n = s->deps.console.close(s->deps.console_state, path);
    s->term_used[path] = 0;
    if (n < 0) s->error = n;
    return Q9IOMAN_OK;
}
static Q9IOMAN_Status term_operate(void *ctx, Q9IOMAN_u16 path, Q9IOMAN_Operation op,
    Q9IOMAN_u32 count, Q9IOMAN_u32 arg1, Q9IOMAN_u32 arg2, Q9IOMAN_Result *result)
{
    struct state *s = ctx; int n;
    (void)arg2;
    if (op == Q9IOMAN_OP_READ || op == Q9IOMAN_OP_READ_LINE)
        n = s->deps.console.read(s->deps.console_state, path, s->buffer, count, op == Q9IOMAN_OP_READ_LINE);
    else if (op == Q9IOMAN_OP_WRITE || op == Q9IOMAN_OP_WRITE_LINE)
        n = s->deps.console.write(s->deps.console_state, path, s->buffer, count, op == Q9IOMAN_OP_WRITE_LINE);
    else if (op == Q9IOMAN_OP_GET_STATUS)
        n = s->deps.console.getstat(s->deps.console_state, path, count, s->buffer, arg1);
    else if (op == Q9IOMAN_OP_SET_STATUS)
        n = s->deps.console.setstat(s->deps.console_state, path, count, s->buffer, arg1);
    else return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    if (n >= 0) result->transferred = (uint32_t)n;
    return status(s, n);
}
static Q9IOMAN_Status remote_open(void *ctx, const char *name, Q9IOMAN_u16 mode, Q9IOMAN_u16 *path)
{
    struct state *s = ctx;
    (void)mode;
    mode = (uint16_t)s->opening_mode;
    unsigned int access = (mode & 3) | (mode & Q9A_MODE_EXEC ? 1U : 0U);
    if (access & ~s->remote_mode) return Q9IOMAN_E_WRONG_MODE;
    unsigned int i;
    for (i = 0; i < 32 && s->remote_used[i]; i++);
    if (i == 32) return Q9IOMAN_E_NO_PATH_SLOTS;
    int n = s->remote.open(s->deps.remote_state, i, name, mode | (unsigned int)s->creating,s->create_permissions,s->create_size);
    if (n < 0) return status(s, n);
    s->remote_used[i] = 1; *path = (uint16_t)i; return Q9IOMAN_OK;
}
static Q9IOMAN_Status remote_close(void *ctx, Q9IOMAN_u16 path)
{
    struct state *s = ctx;
    int n = s->remote.close(s->deps.remote_state, path);
    s->remote_used[path] = 0;
    /* Always release local state, even if a failed stream cannot confirm CLOSE. */
    if (n < 0) s->error = n;
    return Q9IOMAN_OK;
}
static Q9IOMAN_Status remote_operate(void *ctx, Q9IOMAN_u16 path, Q9IOMAN_Operation op,
    Q9IOMAN_u32 arg0, Q9IOMAN_u32 arg1, Q9IOMAN_u32 arg2, Q9IOMAN_Result *result)
{
    struct state *s = ctx; int n;
    (void)arg2;
    if (op == Q9IOMAN_OP_READ || op == Q9IOMAN_OP_READ_LINE) {
        n = op == Q9IOMAN_OP_READ ? s->remote.read(s->deps.remote_state, path, s->buffer, arg0) :
            s->remote.readln(s->deps.remote_state, path, s->buffer, arg0);
        if (n >= 0) result->transferred = (uint32_t)n;
    } else if (op == Q9IOMAN_OP_WRITE || op == Q9IOMAN_OP_WRITE_LINE) {
        n = s->remote.write(s->deps.remote_state, path, s->buffer, arg0, op == Q9IOMAN_OP_WRITE_LINE);
        if (n >= 0) result->transferred = (uint32_t)n;
    } else if (op == Q9IOMAN_OP_SEEK) n = s->remote.seek(s->deps.remote_state, path, arg0);
    else if (op == Q9IOMAN_OP_GET_STATUS && arg0 == Q9A_SS_FDINFO) {
        if (arg1 != sizeof(struct q9a_fd_info) || !s->buffer) return status(s,-225);
        uint32_t id = q9a_desc_u32(s->buffer);
        n = s->remote.info(s->deps.remote_state,path,id,(unsigned char *)s->buffer + 4);
    } else if (op==Q9IOMAN_OP_GET_STATUS && arg0==Q9A_SS_FD) {
        if (arg1>256 || (arg1 && !s->buffer)) return status(s,-225);
        n=s->remote.descriptor(s->deps.remote_state,path,s->buffer,arg1);
    } else if (op == Q9IOMAN_OP_SET_STATUS) n = s->remote.setstat(s->deps.remote_state,path,arg0,arg1);
    else if (op == Q9IOMAN_OP_GET_STATUS) n = s->remote.status(s->deps.remote_state, path, arg0, &result->value);
    else return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    return status(s, n);
}
static struct process_paths *find(struct state *s, uint32_t pid)
{
    for (unsigned int i = 0; i < PROCS; i++) if (s->processes[i].pid == pid) return &s->processes[i];
    return 0;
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
    p->pid = 0;
}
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
static int fork_process(void *ctx, uint32_t pid, uint32_t parent, const char *initial_directory, uint32_t inherit_count)
{
    struct state *s = ctx;
    struct process_paths *source = parent ? find(s, parent) : 0, *p = 0;
    if (inherit_count>32 || !pid || find(s, pid) || (parent && !source)) return -225;
    for (unsigned int i = 0; i < PROCS; i++) if (!s->processes[i].pid) { p = &s->processes[i]; break; }
    if (!p) return -200;
    if(source) memcpy(&p->directories,&source->directories,sizeof(p->directories));
    else {
        int error=resolve(p->directories.data,0,initial_directory);
        if(error) return error;
        memcpy(p->directories.execution,p->directories.data,sizeof(p->directories.data));
    }
    p->pid = pid;
    if (source) {
        for (unsigned int i = 0; i < inherit_count; i++) { p->paths[i] = source->paths[i]; if (p->paths[i]) s->references[p->paths[i]]++; }
    }
    return 0;
}
static int attach_device(struct state *, const char *);
static int same_device(const char *, const char *);
static int64_t dispatch(void *ctx, const struct q9a_io_request *r)
{
    struct state *s = ctx; struct process_paths *p = find(s, r->pid);
    if (!p) return -201;
    s->error = 0; s->buffer = (void *)(uintptr_t)r->buffer;
    if(r->service==Q9A_DIRECTORIES) {
        if(!s->buffer || r->count!=sizeof(p->directories)) return -225;
        memcpy(s->buffer,&p->directories,sizeof(p->directories)); return 0;
    }
    if (r->service==Q9A_I_MAKDIR) {
        if ((r->argument&~UINT64_C(7)) || (r->count&~UINT64_C(0x8777))) return -203;
        char name[256];
        int error=resolve(name,r->argument&Q9A_MODE_EXEC?p->directories.execution:p->directories.data,
                          (const char *)(uintptr_t)r->buffer);
        if (error) return error;
        if ((error=attach_device(s,name))) return error;
        if (!s->remote_attached || !same_device(s->remote_name,name) || !(s->remote_mode&2)) return -203;
        return s->remote.mkdir(s->deps.remote_state,name,(uint32_t)r->count);
    }
    if (r->service == Q9A_I_DELETE) {
        if (r->argument & ~(uint64_t)(7U|Q9A_MODE_DIR)) return -203;
        char name[256];
        int error = resolve(name, r->argument & Q9A_MODE_EXEC ? p->directories.execution : p->directories.data,
                            (const char *)(uintptr_t)r->buffer);
        if (error) return error;
        if ((error = attach_device(s, name))) return error;
        if (!s->remote_attached || !same_device(s->remote_name, name) || !(s->remote_mode & 2)) return -203;
        return s->remote.remove(s->deps.remote_state,name,(unsigned int)r->argument);
    }
    if(r->service==Q9A_I_CHDIR) {
        if(r->argument & ~(uint64_t)Q9A_MODE_EXEC) return -203;
        char name[256]; char *directory=r->argument & Q9A_MODE_EXEC ? p->directories.execution : p->directories.data;
        int error=resolve(name,directory,(const char *)(uintptr_t)r->buffer);
        if(error) return error;
        if((error=attach_device(s,name))) return error;
        uint16_t system;
        s->opening_mode = 1 | Q9A_MODE_DIR | (unsigned int)r->argument;
        Q9IOMAN_Status code=q9ioman_open_resolved(&s->manager,name,1|Q9A_MODE_DIR,&system);
        if(code) return s->error ? s->error : -(int)q9ioman_status_to_error(code);
        code=q9ioman_close(&s->manager,system);
        if(code || s->error) return s->error ? s->error : -(int)q9ioman_status_to_error(code);
        memset(directory,0,256);
        unsigned int i=0; do { directory[i]=name[i]; } while(name[i++]);
        return 0;
    }
    if (r->service == Q9A_I_CREATE || r->service == Q9A_I_OPEN || r->service == Q9A_I_DUP) {
        unsigned int local;
        for (local = 0; local < 32 && p->paths[local]; local++);
        if (local == 32) return -200;
        uint16_t system;
        if (r->service == Q9A_I_DUP) {
            if (r->path >= 32 || !p->paths[r->path]) return -201;
            system = p->paths[r->path];
        } else {
            uint64_t allowed = 3 | Q9A_MODE_EXEC | Q9A_MODE_SHARE | (r->service == Q9A_I_CREATE ?
                Q9A_MODE_EXCL | Q9A_MODE_APPEND | Q9A_MODE_SIZE : Q9A_MODE_DIR);
            if (r->argument & ~allowed) return -203;
            if (r->service==Q9A_I_CREATE && (r->count&~UINT64_C(0x777))) return -203;
            char name[256];
            int error=resolve(name,r->argument & Q9A_MODE_EXEC ? p->directories.execution : p->directories.data,
                              (const char *)(uintptr_t)r->buffer);
            if(error) return error;
            error = attach_device(s, name);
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
    if (op == Q9IOMAN_OP_SET_STATUS && s->reader[system]) return -250;
    int reading = op == Q9IOMAN_OP_READ || op == Q9IOMAN_OP_READ_LINE;
    if (reading && s->reader[system] && s->reader[system] != p->pid) return Q9A_IO_AGAIN;
    Q9IOMAN_Result result;
    Q9IOMAN_Status code = q9ioman_operate(&s->manager, p->paths[r->path], op, (uint32_t)arg, (uint32_t)r->count, 0, &result);
    if (reading) s->reader[system] = s->error == Q9A_IO_AGAIN ? p->pid : 0;
    if (code) return s->error ? s->error : -(int)q9ioman_status_to_error(code);
    if (reading && r->count && !result.transferred) return -211;
    return op == Q9IOMAN_OP_GET_STATUS ? result.value : result.transferred;
}
static int callable(const struct q9a_module_view *v, uintptr_t address)
{
    uintptr_t base = (uintptr_t)v->image;
    return v->size >= 92 && !(address & 3) && address >= base + 88 && address - base < v->size - 4;
}
static int same_device(const char *device, const char *path)
{
    unsigned int i=0;
    while (device[i] && device[i]==path[i]) i++;
    return i && !device[i] && (!path[i] || path[i]=='/');
}
static int attach_device(struct state *s, const char *pathname)
{
    struct q9a_io_dependencies *deps = &s->deps;
    if (!pathname || pathname[0] != '/' || !deps->link_module || !deps->unlink_module) return -225;
    if ((s->attached && same_device(s->device_name,pathname)) ||
        (s->remote_attached && same_device(s->remote_name,pathname))) return 0;
    char name[33]; name[0]='/'; unsigned int i;
    for (i=1;i<sizeof(name)-1 && pathname[i] && pathname[i]!='/';i++) {
        char c=pathname[i]; if(c>='A'&&c<='Z') c+='a'-'A';
        if ((c<'a'||c>'z') && (i==1||c<'0'||c>'9')) return -215;
        name[i]=c;
    }
    if(i==1 || (pathname[i] && pathname[i]!='/')) return -215;
    name[i]=0;
    struct q9a_module_view descriptor={0},manager={0},driver={0};
    if(deps->link_module(deps->module_context,name+1,15,&descriptor)) return -221;
    if(!q9a_desc_range(descriptor.entry,72,descriptor.name)) goto invalid;
    unsigned int kind=q9a_desc_u16(descriptor.image+descriptor.entry+12);
    if(kind==0) {
        struct q9a_descriptor config;
        if(s->attached || !q9a_descriptor_parse(&descriptor,&config) || config.device.mode!=3) goto invalid;
        if(deps->link_module(deps->module_context,config.manager,13,&manager) ||
            deps->link_module(deps->module_context,config.driver,14,&driver)) goto invalid;
        if(!callable(&manager,(uintptr_t)manager.image+manager.entry) || !callable(&driver,(uintptr_t)driver.image+driver.entry)) goto invalid;
        q9a_char_init init_driver=(q9a_char_init)(uintptr_t)(driver.image+driver.entry);
        struct q9a_char_ops chars;
        if(init_driver(deps->driver_state,deps->driver_size,&config.device,&chars) || chars.abi!=Q9A_IO_ABI ||
            chars.state!=deps->driver_state || !callable(&driver,(uintptr_t)chars.read) || !callable(&driver,(uintptr_t)chars.write)) goto invalid;
        q9a_scf_init init_manager=(q9a_scf_init)(uintptr_t)(manager.image+manager.entry);
        if(init_manager(deps->console_state,Q9A_SCF_STATE_SIZE,&chars,&config.path,&config.unit,&deps->console) ||
            deps->console.abi!=Q9A_IO_ABI || !callable(&manager,(uintptr_t)deps->console.open) ||
            !callable(&manager,(uintptr_t)deps->console.read) || !callable(&manager,(uintptr_t)deps->console.write) ||
            !callable(&manager,(uintptr_t)deps->console.close) || !callable(&manager,(uintptr_t)deps->console.getstat) ||
            !callable(&manager,(uintptr_t)deps->console.cancel) || !callable(&manager,(uintptr_t)deps->console.setstat)) goto invalid;
        for(i=0;name[i];i++) s->device_name[i]=name[i]; s->device_name[i]=0;
        s->device_mode=config.device.mode;
        if(q9ioman_register_backend(&s->manager,s->device_name,&s->term_backend,s)) goto invalid;
        s->attached=1;
    } else if(kind==0x8000) {
        struct q9a_remote_descriptor config;
        if(s->remote_attached || !q9a_remote_descriptor_parse(&descriptor,&config)) goto invalid;
        if(deps->link_module(deps->module_context,config.manager,13,&manager) ||
            deps->link_module(deps->module_context,config.driver,14,&driver)) goto invalid;
        if(!callable(&manager,(uintptr_t)manager.image+manager.entry) || !callable(&driver,(uintptr_t)driver.image+driver.entry)) goto invalid;
        q9a_dwio_init init_driver=(q9a_dwio_init)(uintptr_t)(driver.image+driver.entry);
        struct q9a_dwio_ops transport;
        if(init_driver(deps->transport_state,deps->transport_size,&config.device,&transport) || transport.abi!=Q9A_DWIO_ABI ||
            transport.state!=deps->transport_state || !callable(&driver,(uintptr_t)transport.begin) ||
            !callable(&driver,(uintptr_t)transport.read) || !callable(&driver,(uintptr_t)transport.write) ||
            !callable(&driver,(uintptr_t)transport.abort)) goto invalid;
        struct q9a_rfm_config rfm_config={0};
        for(i=0;name[i];i++) rfm_config.device[i]=name[i];
        for(i=0;config.root[i];i++) rfm_config.root[i]=config.root[i];
        q9a_rfm_init init_manager=(q9a_rfm_init)(uintptr_t)(manager.image+manager.entry);
        if(init_manager(deps->remote_state,deps->remote_size,&transport,&rfm_config,&s->remote) || s->remote.abi!=Q9A_RFM_ABI ||
            !callable(&manager,(uintptr_t)s->remote.descriptor) || !callable(&manager,(uintptr_t)s->remote.mkdir) || !callable(&manager,(uintptr_t)s->remote.setstat) ||
            !callable(&manager,(uintptr_t)s->remote.open) || !callable(&manager,(uintptr_t)s->remote.read) ||
            !callable(&manager,(uintptr_t)s->remote.remove) || !callable(&manager,(uintptr_t)s->remote.write) || !callable(&manager,(uintptr_t)s->remote.readln) || !callable(&manager,(uintptr_t)s->remote.seek) ||
            !callable(&manager,(uintptr_t)s->remote.status) || !callable(&manager,(uintptr_t)s->remote.info) || !callable(&manager,(uintptr_t)s->remote.close)) goto invalid;
        for(i=0;name[i];i++) s->remote_name[i]=name[i]; s->remote_name[i]=0;
        if(q9ioman_register_backend(&s->manager,s->remote_name,&s->remote_backend,s)) goto invalid;
        s->remote_mode=config.device.mode; s->remote_attached=1;
    } else goto invalid;
    return 0;
invalid:
    if(driver.image) deps->unlink_module(deps->module_context,&driver);
    if(manager.image) deps->unlink_module(deps->module_context,&manager);
    deps->unlink_module(deps->module_context,&descriptor); return -205;
}

int q9a_ioman_start(void *ctx, size_t size, const struct q9a_io_dependencies *deps, struct q9a_io_ops *ops)
{
    if (size < sizeof(struct state) || !deps) return -1;
    unsigned char *p = ctx; for (size_t i = 0; i < sizeof(struct state); i++) p[i] = 0;
    struct state *s = ctx; s->deps = *deps;
    s->term_backend.open = term_open; s->term_backend.operate = term_operate; s->term_backend.close = term_close;
    s->remote_backend.open = remote_open; s->remote_backend.operate = remote_operate; s->remote_backend.close = remote_close;
    if (deps->path_limit<3 || deps->path_limit>PATHS || q9ioman_init(&s->manager, s->paths, (uint16_t)deps->path_limit)) return -1;
    ops->abi = Q9A_IO_ABI; ops->fork = fork_process; ops->exit = exit_process; ops->cancel = cancel_reads; ops->dispatch = dispatch;
    return 0;
}
