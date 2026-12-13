/* Translate the 32-bit module dispatch ABI at the driver boundary.
 * SCF owns first attach and last detach. Each device owns its callbacks. */
#include "q9char.h"
#include "q9scfdrv.h"

extern int Q9_CHAR_START(void *, size_t, const struct q9a_device_config *,
                         struct q9a_char_ops *, const struct q9a_device_environment *);

struct binding {
    Q9_ScfDrvDispatch dispatch;
    struct q9a_char_ops ops;
    void (*terminate)(void *);
    uint32_t storage[];
};
_Static_assert(offsetof(struct binding, storage) <= Q9_CHAR_BYTES, "driver storage");

uint32_t char_attach(void *globals, Q9_DevList *dev)
{
    struct binding *s = globals;
    struct q9a_device_config config = {.port = (uintptr_t)dev->port};
    struct q9a_device_environment env = {.terminate = &s->terminate};
    s->terminate = 0;
    int err = Q9_CHAR_START(s->storage, Q9_CHAR_BYTES - offsetof(struct binding, storage),
                            &config, &s->ops, &env);
    if (err) return (uint32_t)-err;
    if (s->ops.abi != Q9A_IO_ABI || !s->ops.read || !s->ops.write || !s->ops.control)
        return 208;
    return 0;
}

uint32_t char_detach(void *globals, Q9_DevList *dev)
{
    (void)dev;
    struct binding *s = globals;
    if (s->terminate) s->terminate(s->ops.state);
    s->terminate = 0;
    return 0;
}

static int result(int n)
{
    if (n == Q9A_IO_EOF) return Q9_SCFDRV_EOF;
    return n < 0 ? Q9_SCFDRV_AGAIN : n;
}

int32_t char_read(void *globals, Q9_DevList *dev)
{
    (void)dev;
    struct q9a_char_ops *ops = &((struct binding *)globals)->ops;
    return result(ops->read(ops->state));
}

uint32_t char_write(void *globals, Q9_DevList *dev, uint8_t byte)
{
    (void)dev;
    struct q9a_char_ops *ops = &((struct binding *)globals)->ops;
    ops->write(ops->state, byte);
    return 0;
}

int32_t char_ready(void *globals, Q9_DevList *dev)
{
    (void)dev;
    struct q9a_char_ops *ops = &((struct binding *)globals)->ops;
    return result(ops->control(ops->state, Q9A_SS_READY));
}

#ifdef Q9_CHAR_C_ENTRY
uint32_t mod_entry(Q9_ScfDrvDispatch *dispatch)
{
    *dispatch = (Q9_ScfDrvDispatch){Q9_SCFDRV_MAGIC, char_attach, char_detach,
                                  char_read, char_write, char_ready};
    return 0;
}
#endif
