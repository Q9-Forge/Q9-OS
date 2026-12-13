#include "audio.h"
static struct audio_links devices;
static struct audio_block block;
static int fault;
static void pump(void)
{
    if (q9a_driver_call(&devices.sink, Q9D_POLL, 0, 0) < 0) {
        fault = -205;
        return;
    }
    for (unsigned i = 0; i < 4; i++) {
        if (!q9a_driver_call(&devices.mixer, Q9D_STATUS, 0, 0))
            break;
        int space = q9a_driver_call(&devices.sink, Q9D_TX_SPACE, 0, 0);
        if (space < 0)
            fault = space;
        if (space <= 0)
            break;
        if (!q9a_driver_call(&devices.mixer, AUDIO_MIX, 0, (uintptr_t)&block))
            break;
        int result = q9a_driver_call(&devices.sink, Q9D_TX_WRITE, (uintptr_t)&block, sizeof block);
        if (result < 0) {
            fault = result;
            break;
        }
    }
}
int64_t q9a_driver_dispatch(void *ctx, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)ctx;
    if (op == Q9D_START) {
        if (!a || b != sizeof devices)
            return -225;
        devices = *(const struct audio_links *)a;
        return 0;
    }
    if (op == Q9D_POLL) {
        if (!fault)
            pump();
        return fault;
    }
    if ((op == AUDIO_GET || op == AUDIO_SET) && b) {
        const struct audio_param *p = (const void *)b;
        if (p->code == Q9A_SS_SND_OUTPUTS || p->code == Q9A_SS_SND_CONNECTED ||
            p->code == Q9A_SS_SND_OUTPUT) {
            if (op == AUDIO_SET) {
                if (p->code != Q9A_SS_SND_OUTPUT) return -208;
                if (p->value && (p->value & (p->value-1))) return -225;
                if (p->value && q9a_driver_call(&devices.sink, AUDIO_GET, p->code, 0) == p->value)
                    return 0;
                if (q9a_driver_call(&devices.mixer, AUDIO_USERS, 0, 0) > 1 ||
                    q9a_driver_call(&devices.mixer, Q9D_STATUS, 0, 0) ||
                    q9a_driver_call(&devices.sink, Q9D_TX_FLUSH, 0, 0) > 0)
                    return -250;
            }
            return q9a_driver_call(&devices.sink, op, p->code, op==AUDIO_SET ? p->value : 0);
        }
    }
    if (fault && op == AUDIO_OPEN && !q9a_driver_call(&devices.sink, Q9D_CONTROL, 0, 0))
        fault = 0;
    if (fault && op == AUDIO_CLOSE) {
        const struct audio_param clear = {Q9A_SS_SND_CLEAR, 0};
        q9a_driver_call(&devices.mixer, AUDIO_SET, a, (uintptr_t)&clear);
    }
    if (fault && op != AUDIO_CLOSE)
        return fault;
    return q9a_driver_call(&devices.mixer, op, a, b);
}
