#include "../../../manager/sound/audio.h"
static uint64_t frames;
int64_t q9a_driver_dispatch(void *ctx, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)ctx;
    if (op == Q9D_START || op == Q9D_STOP)
        return 0;
    if (op == Q9D_POLL)
        return 0;
    if (op == Q9D_TX_SPACE)
        return 1;
    if (op == Q9D_STATUS)
        return frames;
    if (op != Q9D_TX_WRITE || !a || b != sizeof(struct audio_block))
        return -225;
    frames += AUDIO_FRAMES;
    return 0;
}
