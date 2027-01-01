/* Character sink. Reading or querying readiness reports end of file. */
#include "../../../include/q9char.h"

static int read_byte(void *state)
{
    (void)state;
    return Q9A_IO_EOF;
}

static int control(void *state, uint32_t op)
{
    return op == Q9A_SS_READY ? read_byte(state) : -208;
}

static void write_byte(void *state, unsigned char byte)
{
    (void)state;
    (void)byte;
}

int q9_null_start(void *ctx, size_t size, const struct q9a_device_config *config,
                  struct q9a_char_ops *ops, const struct q9a_device_environment *env)
{
    (void)size;
    (void)config;
    (void)env;
    if (!ops) return -225;
    *ops = (struct q9a_char_ops){Q9A_IO_ABI, ctx, read_byte, write_byte, control, 0, 0, 0, 0};
    return 0;
}
