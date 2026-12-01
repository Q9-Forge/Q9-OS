/* ARM64 IOMan adapter over Q9's existing CPU-neutral C manager.
 * The core's 32-bit operation arguments carry counts/status, never pointers.
 * Native pointers stay in adapter context or copied pending requests. */
#include "abi.h"
#include "io.h"
#include "descriptor.h"
#include "module_native.h"
#include "../ioman_68k/q9ioman.h"
/* Freestanding compiler helper for native-width structure copies. */
void *memcpy(void *destination, const void *source, size_t count)
{ unsigned char *d = destination; const unsigned char *s = source; while (count--) *d++ = *s++; return destination; }
void *memset(void *destination, int value, size_t count)
{ unsigned char *d = destination; while (count--) *d++ = (unsigned char)value; return destination; }
#define PATHS 64
struct path_name { uint32_t references,length;char text[]; };
struct process_paths {
    uint32_t pid;uint16_t paths[32];struct path_name *directories[2];
    struct q9a_rfm_job *pending;
    uint16_t chdir_system;struct path_name *chdir_name;uint64_t chdir_token;
};
struct state {
    Q9IOMAN_Manager manager;
    Q9IOMAN_Path paths[PATHS];
    Q9IOMAN_BackendOps term_backend, remote_backend;
    struct q9a_io_dependencies deps;
    struct process_paths *caller;
    uint64_t token;unsigned int exiting;uint32_t deferred_closes;
    struct q9a_rfm_job close_job;unsigned int close_busy;
    struct process_paths **processes;
    unsigned int process_capacity;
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
#include "console_paths.h"

#include "remote_jobs.h"

#include "process_paths.h"

#include "path_services.h"

#include "device_attach.h"

int q9a_ioman_start(void *ctx, size_t size, const struct q9a_io_dependencies *deps, struct q9a_io_ops *ops)
{
    if (size < sizeof(struct state) || !deps || !deps->allocate || !deps->release) return -1;
    unsigned char *p = ctx; for (size_t i = 0; i < sizeof(struct state); i++) p[i] = 0;
    struct state *s = ctx; s->deps = *deps;
    s->term_backend.open = term_open; s->term_backend.operate = term_operate; s->term_backend.close = term_close;
    s->remote_backend.open = remote_open; s->remote_backend.operate = remote_operate; s->remote_backend.close = remote_close;
    if (deps->path_limit<3 || deps->path_limit>PATHS || q9ioman_init(&s->manager, s->paths, (uint16_t)deps->path_limit)) return -1;
    ops->abi = Q9A_IO_ABI; ops->fork = fork_process; ops->exit = exit_process; ops->cancel = cancel_reads; ops->dispatch = dispatch;ops->ready=remote_ready;ops->poll=remote_poll;ops->interrupt=remote_interrupt;ops->abandon=abandon_path;
    return 0;
}
