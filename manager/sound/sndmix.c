/* Signed little-endian PCM. A stream keeps its fractional position across writes. */
#include "audio.h"
struct stream {
    unsigned group, gain, live, rate, channels, volume, read, count, phase;
    int16_t pcm[AUDIO_CAPACITY][2];
};
static struct stream streams[AUDIO_PATHS];
static unsigned master = 25;
/* Apply master gain to the entire mix before clipping. Split 100^3
 * into 64 * 15625 to keep the final division native on 32-bit ports. */
static int16_t scaled(int64_t sum)
{
    int64_t value = sum * master;
    if (value >= 32767LL * 1000000) return 32767;
    if (value <= -32768LL * 1000000) return -32768;
    return (int32_t)(value / 64) / 15625;
}
static int render(struct audio_block *block)
{
    unsigned produced = 0;
    for (unsigned f = 0; f < AUDIO_FRAMES; f++) {
        int64_t sum[2] = {0};
        for (unsigned i = 0; i < AUDIO_PATHS; i++) {
            struct stream *s = streams + i;
            if (!s->count)
                continue;
            produced = f + 1;
            for (unsigned c = 0; c < 2; c++)
                sum[c] += s->pcm[s->read][c] * (int64_t)s->volume * s->gain;
            s->phase += s->rate;
            if (s->phase >= Q9A_SND_RATE) {
                s->phase -= Q9A_SND_RATE;
                s->read = (s->read + 1) % AUDIO_CAPACITY;
                s->count--;
            }
        }
        for (unsigned c = 0; c < 2; c++)
            block->samples[f][c] = scaled(sum[c]);
    }
    return produced;
}
int64_t q9a_driver_dispatch(void *ctx, uint64_t op, uintptr_t id, uintptr_t arg)
{
    (void)ctx;
    if (op == Q9D_START || op == Q9D_STOP)
        return 0;
    if (op == AUDIO_USERS) {
        unsigned users=0;
        for (unsigned i=0;i<AUDIO_PATHS;i++)
            users+=streams[i].live;
        return users;
    }
    if (op == AUDIO_GAIN) {
        if (!id || arg > 100) return -225;
        for (unsigned i=0; i<AUDIO_PATHS; ++i)
            if (streams[i].group == id) streams[i].gain = arg;
        return 0;
    }
    if (op == AUDIO_OPEN) {
        if (arg > 100) return -225;
        for (unsigned i = 0; i < AUDIO_PATHS; i++)
            if (!streams[i].live && !streams[i].count) {
                struct stream *s = streams + i;
                s->read = s->phase = 0;
                s->rate = Q9A_SND_RATE;
                s->group = id;
                s->gain = id ? arg : 100;
                s->volume = 100;
                s->channels = 2;
                s->live = 1;
                return i;
            }
        return -200;
    }
    if (op == AUDIO_MIX)
        return render((struct audio_block *)arg);
    if (op == Q9D_STATUS) {
        for (unsigned i = 0; i < AUDIO_PATHS; i++)
            if (streams[i].count)
                return 1;
        return 0;
    }
    if (id >= AUDIO_PATHS || !streams[id].live)
        return -201;
    struct stream *s = streams + id;
    unsigned stride = s->channels * 2;
    if (op == AUDIO_CLOSE) {
        s->live = 0;
        return 0;
    }
    if (op == Q9D_WRITE) {
        const struct q9a_output_span *data = (void *)arg;
        if (data->count % stride || data->count > 4096)
            return -225;
        if (data->count / stride > AUDIO_CAPACITY - s->count)
            return -246;
        for (unsigned k = 0; k < data->count; k += stride) {
            unsigned tail = (s->read + s->count++) % AUDIO_CAPACITY;
            for (unsigned c = 0; c < 2; c++) {
                const uint8_t *p = data->bytes + k + (s->channels == 2 ? 2 * c : 0);
                s->pcm[tail][c] = (int16_t)(p[0] | (p[1] << 8));
            }
        }
        return data->count;
    }
    if (op != AUDIO_GET && op != AUDIO_SET)
        return -208;
    const struct audio_param *p = (void *)arg;
    if (op == AUDIO_GET) {
        switch (p->code) {
        case Q9A_SS_SND_SPACE:
            return (AUDIO_CAPACITY - s->count) * stride;
        case Q9A_SS_SND_PENDING:
            return s->count * stride;
        case Q9A_SS_SND_FORMAT:
            return Q9A_SND_FORMAT(s->rate, s->channels);
        case Q9A_SS_SND_MASTER:
            return master;
        case Q9A_SS_SND_VOLUME:
            return s->volume;
        default:
            return -208;
        }
    }
    switch (p->code) {
    case Q9A_SS_SND_FORMAT: {
        unsigned rate = p->value & 65535, channels = p->value >> 16;
        if (rate < 8000 || rate > Q9A_SND_RATE || (channels != 1 && channels != 2))
            return -225;
        if (s->count)
            return -250;
        s->rate = rate;
        s->channels = channels;
        s->phase = 0;
        return 0;
    }
    case Q9A_SS_SND_MASTER:
        if (p->value > 100) return -225;
        master = p->value;
        return 0;
    case Q9A_SS_SND_VOLUME:
        if (p->value > 100)
            return -225;
        s->volume = p->value;
        return 0;
    case Q9A_SS_SND_CLEAR:
        s->phase = s->count = 0;
        return 0;
    default:
        return -208;
    }
}
