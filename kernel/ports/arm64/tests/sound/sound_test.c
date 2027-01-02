/* The actual native dispatchers use separate data bases on ARM64. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define q9a_driver_dispatch mix
#include "../../../../../manager/sound/sndmix.c"
#undef q9a_driver_dispatch
#define q9a_driver_dispatch null_output
#include "../../../../../driver/sound/null/sndnull.c"
#undef q9a_driver_dispatch
#define q9a_driver_dispatch fm
#include "../../../../../manager/sound/sndfm.c"
#undef q9a_driver_dispatch
static int param(unsigned op, int path, unsigned code, unsigned value)
{
    struct audio_param p = {code, value};
    return fm(0, op, path, (uintptr_t)&p);
}
static int send(int path, const void *p, unsigned n)
{
    struct q9a_output_span data = {p, n};
    return fm(0, Q9D_WRITE, path, (uintptr_t)&data);
}
static int pending(int path) { return param(AUDIO_GET, path, Q9A_SS_SND_PENDING, 0); }
static int open_stream_for(const char *name, unsigned group)
{
    const struct audio_open request = {name, group, 100};
    return fm(0, AUDIO_OPEN, (uintptr_t)&request, sizeof request);
}
static int64_t two_outputs(void *ctx, uint64_t op, uintptr_t a, uintptr_t b)
{
    static unsigned output = Q9A_SND_LINEOUT;
    if (op == AUDIO_GET && a == Q9A_SS_SND_OUTPUTS)
        return Q9A_SND_SPEAKER | Q9A_SND_LINEOUT;
    if (op == AUDIO_GET && a == Q9A_SS_SND_OUTPUT) return output;
    if (op == AUDIO_SET && a == Q9A_SS_SND_OUTPUT) {
        output = b;
        return 0;
    }
    return null_output(ctx, op, a, b);
}
int main(void)
{
    struct audio_links links = {{0, mix}, {0, null_output}};
    assert(!fm(0, Q9D_START, (uintptr_t)&links, sizeof links));
    for (unsigned i = 0; i < AUDIO_PATHS; i++)
        assert(open_stream_for("/snd", i+1) == (int)i);
    assert(open_stream_for("/snd", 0) == -200);
    assert(param(AUDIO_GET,0,Q9A_SS_SND_MASTER,0)==25);
    assert(param(AUDIO_SET,0,Q9A_SS_SND_MASTER,101)==-225);
    assert(param(AUDIO_GET,31,Q9A_SS_SND_MASTER,0)==25);
    int16_t full[] = {30000,-30000};
    struct audio_block sample;
    assert(send(1,full,4)==4 && send(2,full,4)==4);
    assert(mix(0,AUDIO_MIX,0,(uintptr_t)&sample)==1);
    assert(sample.samples[0][0]==15000 && sample.samples[0][1]==-15000);
    assert(send(2,full,4)==4);
    assert(!param(AUDIO_SET,1,Q9A_SS_SND_MASTER,0));
    assert(!param(AUDIO_GET,2,Q9A_SS_SND_MASTER,0));
    assert(mix(0,AUDIO_MIX,0,(uintptr_t)&sample)==1 && !pending(2));
    assert(!sample.samples[0][0] && !sample.samples[0][1]);
    assert(param(AUDIO_GET,2,Q9A_SS_SND_VOLUME,0)==100);
    assert(!param(AUDIO_SET,0,Q9A_SS_SND_MASTER,100));
    puts("PASS master default, pre-clip scaling, live mute, range and per-stream isolation");
    assert(param(AUDIO_SET,0,Q9A_SS_SND_OUTPUTS,0)==-208);
    assert(param(AUDIO_SET,0,Q9A_SS_SND_OUTPUT,Q9A_SND_HDMI|Q9A_SND_PHONES)==-225);
    assert(param(AUDIO_SET,0,Q9A_SS_SND_OUTPUT,Q9A_SND_HDMI)==-250);
    assert(param(AUDIO_SET, 0, Q9A_SS_SND_FORMAT, Q9A_SND_FORMAT(0, 2)) == -225);
    assert(param(AUDIO_SET, 0, Q9A_SS_SND_VOLUME, 101) == -225);
    assert(!param(AUDIO_SET, 0, Q9A_SS_SND_FORMAT, Q9A_SND_FORMAT(24000, 1)));
    assert(!param(AUDIO_SET, 0, Q9A_SS_SND_VOLUME, 50));
    int16_t mono[] = {20000, -20000}, stereo[] = {30000, -30000, 0, 1, 1000, -30000};
    assert(send(0, mono, 3) == -225);
    assert(send(0, mono, 4) == 4 && pending(0) == 4);
    assert(param(AUDIO_SET, 0, Q9A_SS_SND_FORMAT, Q9A_SND_FORMAT(8000, 1)) == -250);
    assert(send(1, stereo, 12) == 12);
    struct audio_block out;
    assert(mix(0, AUDIO_MIX, 0, (uintptr_t)&out) == 4);
    int16_t want[] = {32767, -20000, 10000, 10001, -9000, -32768, -10000, -10000, 0, 0};
    assert(!memcmp(out.samples, want, sizeof want));
    assert(!pending(0) && !pending(1));
    int16_t zeros[2048] = {0};
    for (int i = 0; i < 4; i++)
        assert(send(1, zeros, sizeof zeros) == 4096);
    assert(send(1, zeros, 4) == -246);
    assert(!param(AUDIO_GET, 1, Q9A_SS_SND_SPACE, 0));
    assert(!fm(0, AUDIO_CLOSE, 1, 0));
    assert(open_stream_for("/snd", 0) == -200);
    for (int i = 0; i < 3; i++)
        assert(!fm(0, Q9D_POLL, 0, 0));
    assert(frames == 9 * AUDIO_FRAMES);
    assert(open_stream_for("/snd", 0) == 1);
    assert(send(1, stereo, 12) == 12 && !param(AUDIO_SET, 1, Q9A_SS_SND_CLEAR, 0));
    assert(!pending(1) && pending(AUDIO_PATHS) == -201);
    assert(!param(AUDIO_SET, 2, Q9A_SS_SND_FORMAT, Q9A_SND_FORMAT(44100, 1)));
    assert(send(2, zeros, 882) == 882);
    assert(mix(0, AUDIO_MIX, 0, (uintptr_t)&out) == 480 && !pending(2));
    assert(!fm(0,AUDIO_GAIN,32,0));
    assert(send(31,stereo,4)==4 && mix(0,AUDIO_MIX,0,(uintptr_t)&out)==1);
    assert(!out.samples[0][0] && !pending(31));
    assert(!fm(0,AUDIO_GAIN,32,50));
    assert(send(31,stereo,4)==4 && mix(0,AUDIO_MIX,0,(uintptr_t)&out)==1);
    assert(out.samples[0][0]==15000);
    for(unsigned i=0;i<AUDIO_PATHS;i++) assert(send(i,stereo,4)==4);
    assert(mix(0,AUDIO_MIX,0,(uintptr_t)&out)>0 && out.samples[0][0]==32767);
    puts("PASS 32 streams with independent session gain and muted drain");
    puts("PASS /snd streams, rates, PCM mixing, volume, saturation, backpressure, drain and reuse");

    for (unsigned i=0; i<AUDIO_PATHS; ++i) assert(!fm(0, AUDIO_CLOSE, i, 0));
    while (mix(0, AUDIO_MIX, 0, (uintptr_t)&out)) {}
    links.sink.entry = two_outputs;
    assert(!fm(0, Q9D_START, (uintptr_t)&links, sizeof links));
    int speaker = open_stream_for("/snd/out/internal_speaker", 0);
    assert(speaker >= 0);
    assert(open_stream_for("/snd/out/headphones", 0) == -Q9_ERR_NOTRDY);
    assert(open_stream_for("/snd/out/line_out", 0) == -Q9_ERR_DEVBSY);
    assert(open_stream_for("/snd", 0) == -Q9_ERR_DEVBSY);
    int companion = open_stream_for("/snd/out/internal_speaker", 0);
    assert(companion >= 0 && companion != speaker);
    assert(param(AUDIO_SET, speaker, Q9A_SS_SND_OUTPUT, Q9A_SND_LINEOUT) == -Q9_ERR_DEVBSY);
    assert(send(speaker, stereo, 4) == 4);
    assert(send(companion, stereo, 4) == 4);
    assert(!fm(0, AUDIO_CLOSE, speaker, 0) && !fm(0, AUDIO_CLOSE, companion, 0));
    assert(open_stream_for("/snd", 0) == -Q9_ERR_DEVBSY);
    assert(!fm(0, Q9D_POLL, 0, 0));
    int legacy = open_stream_for("/snd", 0);
    assert(legacy >= 0 && param(AUDIO_GET, legacy, Q9A_SS_SND_OUTPUT, 0) == Q9A_SND_LINEOUT);
    assert(!fm(0, AUDIO_CLOSE, legacy, 0));
    puts("PASS named streams share one route, protect queued audio, and restore the default");
}
