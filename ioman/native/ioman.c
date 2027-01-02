/* Native IOMan adapter over Q9's existing CPU-neutral C manager.
 * The core's 32-bit operation arguments carry counts/status, never pointers.
 * Native pointers stay in adapter context or copied pending requests. */
#include "abi.h"
#include "../core/paths.h"
#include "../core/aliases.h"
#include "io.h"
#include "descriptor.h"
#include "module_native.h"
#include "../../include/q9block_manager.h"
#include "../../manager/sound/audio.h"
#include "../../manager/pipe/pipe_common/pipe.h"
#include "../core/q9ioman.h"
/* Freestanding compiler helper for native-width structure copies. */
void *memcpy(void *destination, const void *source, size_t count)
{ unsigned char *d = destination; const unsigned char *s = source; while (count--) *d++ = *s++; return destination; }
void *memset(void *destination, int value, size_t count)
{ unsigned char *d = destination; while (count--) *d++ = (unsigned char)value; return destination; }
#define PATHS 64
#define CONSOLES 25
struct path_name { uint32_t references,length;char text[]; };
struct remote_device;
struct state;
struct attachment_modules {
    struct q9a_module_view descriptor,manager,driver;
};
struct native_device {
    struct native_device *next;
    struct q9a_module_view module;
    struct q9a_native_allocation storage;
    unsigned failed,type;
    uint32_t port;
};
struct console_binding {
    struct q9a_module_view descriptor,manager,driver;
    struct q9a_file_ops ops;
    void (*terminate)(void *);
    unsigned paths,holds,handle;
};
struct console_device {
    struct console_binding *binding;
    struct state *owner;
    Q9IOMAN_BackendOps backend;
    struct q9a_char_ops chars;
    q9a_session_hook session;
    unsigned gain;
    void *driver_state,*manager_state;
    size_t driver_size;
    char name[33],alias[33];
    unsigned int mode,attached;
    unsigned char used[PATHS];
};
struct process_paths {
    struct q9_pipe_job *pipe_pending;
    unsigned terminal;
    uint64_t born;
    /* Keyboard signals: parent's birth number, number of the last finished console read, its
     * system path, and whether the process ever forked. */
    uint64_t parent, read_at;
    uint16_t read_path;
    uint8_t forked;
    uint32_t pid;uint32_t paths[32];struct path_name *directories[2];
    struct q9a_rfm_job *pending;struct remote_device *pending_device;
    uint16_t chdir_system;struct path_name *chdir_name;uint64_t chdir_token;
};
/* One attached remote drive (RFM or DHF descriptor). Its manager and transport keep their state
   in the kernel blocks of the same index; backend paths 0..31 are numbered per drive. */
struct remote_device {
    struct remote_device *next_local;
    struct state *owner;
    Q9IOMAN_BackendOps backend;
    struct q9a_rfm_ops ops;
    /* Local volumes share the hardware instance, never the manager data. */
    struct q9a_driver_instance block;
    struct q9a_native_allocation fileman;
    uint32_t partition;
    void *manager_state,*transport_state;
    void (*abort_transport)(void *);
    int (*stop_transport)(void *);
    struct attachment_modules modules;
    unsigned handle,holds;
    unsigned int attached, mode;
    char name[33];
    char manager[32], driver[32];uint64_t port;   /* identity of the hardware */
    unsigned char used[32];
    uint32_t deferred_closes;
    struct q9a_rfm_job close_job;unsigned int close_busy;
};
struct state {
    Q9IOMAN_Manager manager;
    Q9IOMAN_Path paths[PATHS];
    Q9IOMAN_BackendOps sound_backend;
    struct q9a_driver_instance sound;
    char sound_name[33];
    Q9IOMAN_BackendOps pipe_backend;
    struct q9_pipe_ops pipe;void *pipe_state;
    char pipe_name[33];unsigned int pipe_attached;
    struct attachment_modules pipe_modules;
    unsigned pipe_handle,pipe_holds;
    struct q9a_io_dependencies deps;
    struct process_paths *caller;
    uint64_t births, token;unsigned int exiting;
    struct process_paths **processes;
    unsigned int process_capacity;
    uint32_t references[PATHS + 1];
    int retain_read;
    uint32_t reader[PATHS + 1];
    void *buffer;
    int error, creating;
    unsigned int opening_mode;
    uint32_t create_permissions, create_size;
    struct console_device consoles[CONSOLES];
    unsigned int console_count,next_handle;
    Q9_AliasList *path_aliases;
    struct remote_device *locals;
    unsigned int remote_count;
    struct remote_device remotes[Q9A_REMOTE_DEVICES];
    /* Further device names of an attached drive: a descriptor with the same manager, driver
       and port names the same hardware, so it shares the drive instead of a second attachment. */
    struct { char name[33]; struct remote_device *device; } aliases[Q9A_REMOTE_DEVICES];
    struct native_device *native;
};
_Static_assert(sizeof(struct state) <= Q9A_IO_STATE_SIZE, "IOMan state capacity");
static Q9IOMAN_Status status(struct state *s, int n)
{
    if (n >= 0) return Q9IOMAN_OK;
    s->error = n; return Q9IOMAN_E_INVALID_ARGUMENT;
}
static int attach_device(struct state *,const char *);
static int same_text(const char *,const char *);
static struct console_device *console_named(struct state *,const char *);
static struct remote_device *remote_named(struct state *,const char *);
#include "native_devices.h"
#include "sound_paths.h"
#include "console_paths.h"

#include "remote_jobs.h"

#include "pipe_paths.h"

static int resolve_path(struct state *s,char out[256],const char *base,const char *input)
{
    if(!input) return -215;
    while(input[0]=='/' && input[1]=='/') ++input;
    if(!alias_lookup(s->path_aliases,input)) return q9_resolve(out,base,input);
    char expanded[256];
    int error=alias_expand(s->path_aliases,input,expanded);
    return error ? -error : q9_resolve(out,base,expanded);
}
#include "process_paths.h"

static int attach_for_open(struct state *,const char *,char *,int scf_only);
static int64_t device_reference(struct state *,const struct q9a_io_request *);
#include "path_services.h"

#include "device_attach.h"

int q9a_ioman_start(void *ctx, size_t size, const struct q9a_io_dependencies *deps, struct q9a_io_ops *ops)
{
    if (size < sizeof(struct state) || !deps || !deps->allocate || !deps->release) return -1;
    unsigned char *p = ctx; for (size_t i = 0; i < sizeof(struct state); i++) p[i] = 0;
    struct state *s = ctx; s->deps = *deps;
    for(unsigned int i=0;i<CONSOLES;i++) {
        s->consoles[i].owner=s;
        s->consoles[i].backend.open=term_open;
        s->consoles[i].backend.operate=term_operate;
        s->consoles[i].backend.close=term_close;
    }
    s->pipe_backend.open=pipe_open;s->pipe_backend.operate=pipe_operate;s->pipe_backend.close=pipe_close;
    s->remote_count = deps->remote_count ? deps->remote_count : 1;
    if (s->remote_count > Q9A_REMOTE_DEVICES) s->remote_count = Q9A_REMOTE_DEVICES;
    for (unsigned int i = 0; i < Q9A_REMOTE_DEVICES; i++) {
        struct remote_device *r = &s->remotes[i]; r->owner = s;
        r->backend.open = remote_open; r->backend.operate = remote_operate; r->backend.close = remote_close;
    }
    if (deps->path_limit<3 || deps->path_limit>PATHS || q9ioman_init(&s->manager, s->paths, (uint16_t)deps->path_limit)) return -1;
    if(deps->system_device && !same_text(deps->system_device,"/dd") &&
       alias_define(&s->path_aliases,"dd",deps->system_device,deps->allocate,deps->release)) return -1;
    ops->abi = Q9A_IO_ABI; ops->fork = fork_process; ops->exit = exit_process; ops->cancel = cancel_reads; ops->dispatch = dispatch;ops->ready=remote_ready;ops->poll=remote_poll;ops->interrupt=remote_interrupt;ops->abandon=abandon_path;ops->diagnostic=diagnostic;ops->control=control;
    return 0;
}
