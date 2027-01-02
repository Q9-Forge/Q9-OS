/* ARM64 file-manager port of dhfmgr_68k: Q9 calls become DHF commands. */
#include "../../include/q9errno.h"
#include "rfm.h"

#define CMD_CREATE 1
#define CMD_OPEN 2
#define CMD_SEEK 3
#define CMD_READ 4
#define CMD_WRITE 5
#define CMD_READLN 6
#define CMD_WRITELN 7
#define CMD_GETSTT 8
#define CMD_SETSTT 9
#define CMD_CLOSE 10
#define CMD_DELETE 11
#define CMD_MKDIR 12
#define CMD_RMDIR 14
#define CMD_GETFD 20
#define CMD_SETATTR 21
#define CMD_GETPOS 22
#define CMD_ISEOF 23
#define CMD_FDINF 26
#define CMD_SETATTR_NATIVE 30
#define CMD_MKDIR_NATIVE 31
#define CMD_CHECK_EXEC 32

struct state {
    struct q9a_dwio_ops driver;
    unsigned short open[32];
};

static void put32(unsigned char *p, uint32_t v) {
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}
static uint32_t get32(const unsigned char *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 |
           p[3];
}

static int execute(struct state *s, unsigned int command, uint32_t path,
                   const void *name, const void *buffer, uint32_t a1value,
                   uint32_t d1, uint32_t d2, uint32_t *result) {
    uintptr_t a0 = (uintptr_t)name, a1 = buffer ? (uintptr_t)buffer : a1value;
    unsigned char block[40] = {0};
    put32(block + 32, (uint32_t)((uint64_t)a0 >> 32));
    put32(block + 36, (uint32_t)((uint64_t)a1 >> 32));
    block[1] = command;
    put32(block + 8, (uint32_t)a0);
    put32(block + 12, (uint32_t)a1);
    put32(block + 16, path);
    put32(block + 20, d1);
    put32(block + 24, d2);
    /* Q9 requires exclusive-share conflicts between separate open paths. */
    put32(block + 28, path + 1U);
    int error = s->driver.dhf_command(s->driver.state, block);
    if (result)
        *result = get32(block + 20);
    return error;
}

static uint32_t legacy_attributes(uint32_t value) {
    return (value & 7U) | ((value >> 5) & 0x38U) |
           ((value & 0x8000U) ? 0x80U : 0U);
}

static int manager_open(void *context, unsigned int path, const char *name,
                        unsigned int mode, uint32_t permissions,
                        uint32_t initial_size) {
    struct state *s = context;
    if (path >= 32 || s->open[path] || !name)
        return -Q9_ERR_BMODE;
    int create = (mode & 0x100U) != 0;
    unsigned int flags = mode & (0x80U | 0x40U | 7U);
    if (create && (mode & 0x20U))
        flags |= 0x10U;
    if (create && (mode & 0x2000U))
        flags |= 0x20U;
    /* The legacy backend creates exclusively. On an existing file Q9 Create
       opens it and applies the native truncate/append policy unless EXCL is
       set.
     */
    int error =
        execute(s, create ? CMD_CREATE : CMD_OPEN, path, name, 0, initial_size,
                create ? legacy_attributes(permissions) : 0, flags, 0);
    int existing = create && error == -218 && !(mode & 0x10U);
    if (existing) {
        unsigned int open_flags = (flags & ~0x20U) | 2U;
        error = execute(s, CMD_OPEN, path, name, 0, 0, 0, open_flags, 0);
    }
    if (error)
        return error;
    s->open[path] = (mode & 0xffU) | 0x100U;
    if (!create && (mode & 4U) && s->driver.dhf_version >= 2)
        error = execute(s, CMD_CHECK_EXEC, path, 0, 0, 0, 0, 0, 0);
    if (create && existing && (!(mode & 0x20U) || (mode & 0x2000U))) {
        error = execute(s, CMD_SETSTT, path, 0, 0, 0,
                        (mode & 0x2000U) ? initial_size : 0, 0, 0);
    }
    if (create && !error) {
        error = execute(
            s, s->driver.dhf_version >= 2 ? CMD_SETATTR_NATIVE : CMD_SETATTR,
            path, 0, 0, 0,
            s->driver.dhf_version >= 2 ? permissions
                                       : legacy_attributes(permissions),
            0, 0);
    }
    if (create && !error && (mode & 0x20U)) {
        unsigned char stats[16];
        error = execute(s, CMD_GETSTT, path, 0, stats, 0, 0, 0, 0);
        if (!error)
            error = execute(s, CMD_SEEK, path, 0, 0, 0, get32(stats), 0, 0);
    }
    if (error) {
        (void)execute(s, CMD_CLOSE, path, 0, 0, 0, 0, 0, 0);
        s->open[path] = 0;
    }
    return error;
}

static int manager_close(void *context, unsigned int path) {
    struct state *s = context;
    if (path >= 32 || !s->open[path])
        return -201;
    int error = execute(s, CMD_CLOSE, path, 0, 0, 0, 0, 0, 0);
    if (!error)
        s->open[path] = 0;
    return error;
}

static int transfer(void *context, unsigned int path, void *buffer,
                    unsigned int count, unsigned int command) {
    struct state *s = context;
    if (path >= 32 || !s->open[path] || count > 4096 || (count && !buffer))
        return -225;
    unsigned int needed =
        (command == CMD_READ || command == CMD_READLN) ? 5U : 2U;
    if (!(s->open[path] & needed))
        return -Q9_ERR_BMODE;
    if (!count)
        return 0;
    uint32_t actual = 0;
    int error = execute(s, command, path, 0, buffer, 0, count, 0, &actual);
    return error ? error : (int)actual;
}
static int manager_read(void *s, unsigned int p, void *b, unsigned int n) {
    return transfer(s, p, b, n, CMD_READ);
}
static int manager_readln(void *s, unsigned int p, void *b, unsigned int n) {
    return transfer(s, p, b, n, CMD_READLN);
}
static int manager_write(void *s, unsigned int p, const void *b, unsigned int n,
                         int line) {
    return transfer(s, p, (void *)b, n, line ? CMD_WRITELN : CMD_WRITE);
}
static int manager_seek(void *context, unsigned int path, uint32_t position) {
    struct state *s = context;
    if (path >= 32 || !s->open[path])
        return -201;
    return execute(s, CMD_SEEK, path, 0, 0, 0, position, 0, 0);
}
static int manager_status(void *context, unsigned int path, unsigned int code,
                          uint32_t *value) {
    struct state *s = context;
    if (path >= 32 || !s->open[path] || !value)
        return -201;
    if (code == 5)
        return execute(s, CMD_GETPOS, path, 0, 0, 0, 0, 0, value);
    if (code == 6) {
        int error = execute(s, CMD_ISEOF, path, 0, 0, 0, 0, 0, 0);
        if (error == -211) {
            *value = 211;
            return 0;
        }
        if (!error)
            *value = 0;
        return error;
    }
    if (code == 2) {
        unsigned char stats[16];
        int error = execute(s, CMD_GETSTT, path, 0, stats, 0, 0, 0, 0);
        if (!error)
            *value = get32(stats);
        return error;
    }
    return -208;
}
static int manager_descriptor(void *context, unsigned int path, void *buffer,
                              unsigned int count) {
    struct state *s = context;
    if (path >= 32 || !s->open[path] || count > 256 || (count && !buffer))
        return -225;
    return count ? execute(s, CMD_GETFD, path, 0, buffer, 0, count, 0, 0) : 0;
}
static int manager_info(void *context, unsigned int path, uint32_t id,
                        void *buffer) {
    struct state *s = context;
    if (path >= 32 || !s->open[path] || !id || !buffer)
        return -225;
    return execute(s, CMD_FDINF, path, 0, buffer, 0, 256, id, 0);
}
static int manager_remove(void *context, const char *name, unsigned int mode) {
    return execute(context, (mode & 0x80) ? CMD_RMDIR : CMD_DELETE, 0, name, 0,
                   0, 0, 0, 0);
}
static int manager_mkdir(void *context, const char *name,
                         uint32_t permissions) {
    struct state *s = context;
    return execute(s, s->driver.dhf_version >= 2 ? CMD_MKDIR_NATIVE : CMD_MKDIR,
                   0, name, 0, 0,
                   s->driver.dhf_version >= 2 ? permissions
                                              : legacy_attributes(permissions),
                   0, 0);
}
static int manager_setstat(void *context, unsigned int path, unsigned int code,
                           uint32_t value) {
    struct state *s = context;
    if (path >= 32 || !s->open[path])
        return -201;
    if (code == 2 && !(s->open[path] & 2U))
        return -Q9_ERR_BMODE;
    if (code == 2)
        return execute(s, CMD_SETSTT, path, 0, 0, 0, value, 0, 0);
    if (code == 0x1c)
        return execute(
            s, s->driver.dhf_version >= 2 ? CMD_SETATTR_NATIVE : CMD_SETATTR,
            path, 0, 0, 0,
            s->driver.dhf_version >= 2 ? value : legacy_attributes(value), 0,
            0);
    return -208;
}

static void submit(void *context, struct q9a_rfm_job *j) {
    int result = -225;
    switch (j->operation) {
    case Q9R_OPEN:
        result = manager_open(context, j->path, j->name, j->mode,
                              j->permissions, j->initial_size);
        break;
    case Q9R_CLOSE:
        result = manager_close(context, j->path);
        break;
    case Q9R_CLOSE_MASK:
        for (unsigned int i = 0; i < 32; i++)
            if (j->value & (1U << i))
                (void)manager_close(context, i);
        result = 0;
        break;
    case Q9R_READ:
        result = manager_read(context, j->path, j->data, j->count);
        break;
    case Q9R_READLN:
        result = manager_readln(context, j->path, j->data, j->count);
        break;
    case Q9R_WRITE:
    case Q9R_WRITLN:
        result = manager_write(context, j->path, j->data, j->count,
                               j->operation == Q9R_WRITLN);
        break;
    case Q9R_SEEK:
        result = manager_seek(context, j->path, j->argument);
        break;
    case Q9R_STATUS:
        result = manager_status(context, j->path, j->argument, &j->value);
        break;
    case Q9R_INFO:
        result = manager_info(context, j->path, j->argument, j->data);
        break;
    case Q9R_DESCRIPTOR:
        result = manager_descriptor(context, j->path, j->data, j->count);
        break;
    case Q9R_REMOVE:
        result = manager_remove(context, j->name, j->mode);
        break;
    case Q9R_MKDIR:
        result = manager_mkdir(context, j->name, j->permissions);
        break;
    case Q9R_SETSTAT:
        result = manager_setstat(context, j->path, j->argument, j->value);
        break;
    }
    j->result = result;
    j->done = 1;
}
static void cancel(void *context, struct q9a_rfm_job *job) {
    (void)context;
    (void)job;
}
static void poll(void *context) { (void)context; }
static int interrupt(void *context, uint32_t irq) {
    (void)context;
    (void)irq;
    return 0;
}

int q9a_dhfmgr_start(void *context, size_t size,
                     const struct q9a_dwio_ops *driver,
                     const struct q9a_rfm_config *config,
                     struct q9a_rfm_ops *ops) {
    if (!context || size < sizeof(struct state) || !driver ||
        driver->abi != Q9A_DWIO_ABI || !driver->dhf_command || !config || !ops)
        return -225;
    struct state *s = context;
    unsigned char *p = context;
    for (size_t i = 0; i < sizeof(*s); i++)
        p[i] = 0;
    p = (unsigned char *)&s->driver;
    const unsigned char *source = (const unsigned char *)driver;
    /* stop belongs to IOMan and is outside the original transport prefix. */
    for (size_t i = 0; i < offsetof(struct q9a_dwio_ops,stop); i++)
        p[i] = source[i];
    ops->abi = Q9A_RFM_ABI;
    ops->open = manager_open;
    ops->close = manager_close;
    ops->read = manager_read;
    ops->readln = manager_readln;
    ops->write = manager_write;
    ops->seek = manager_seek;
    ops->status = manager_status;
    ops->descriptor = manager_descriptor;
    ops->info = manager_info;
    ops->remove = manager_remove;
    ops->mkdir = manager_mkdir;
    ops->setstat = manager_setstat;
    ops->submit = submit;
    ops->cancel = cancel;
    ops->poll = poll;
    ops->interrupt = interrupt;
    return 0;
}
