#include "audio.h"
#include "../../include/q9errno.h"
static struct audio_links devices;
static struct audio_block block;
static int fault;
static unsigned saved_output; /* Default route before a named stream borrowed the sink. */
static uint32_t named_paths;
_Static_assert(AUDIO_PATHS <= 32, "named stream mask");

static int matches(const char *name, const char *candidate)
{
    while (*name && *name == *candidate) { ++name; ++candidate; }
    return *name == *candidate;
}

/* IOMan has already selected this descriptor. Only the suffix is ours. */
static int endpoint(const char *name)
{
    if (!name || *name != '/' || !name[1]) return -Q9_ERR_BPNAM;
    do { ++name; } while (*name && *name != '/');
    if (!*name) return 0;
    if (matches(name, "/out/hdmi")) return Q9A_SND_HDMI;
    if (matches(name, "/out/headphones")) return Q9A_SND_PHONES;
    if (matches(name, "/out/internal_speaker")) return Q9A_SND_SPEAKER;
    if (matches(name, "/out/line_out")) return Q9A_SND_LINEOUT;
    return -Q9_ERR_NOTRDY;
}

static int route_busy(void)
{
    int queued = q9a_driver_call(&devices.sink, Q9D_TX_FLUSH, 0, 0);
    return q9a_driver_call(&devices.mixer, AUDIO_USERS, 0, 0) ||
           q9a_driver_call(&devices.mixer, Q9D_STATUS, 0, 0) || queued > 0;
}

static int select_route(unsigned output)
{
    return q9a_driver_call(&devices.sink, AUDIO_SET, Q9A_SS_SND_OUTPUT, output);
}

static int open_stream(const struct audio_open *request)
{
    if (request->gain > 100) return -225;
    int output = endpoint(request->name);
    if (output < 0) return output;
    if (output) {
        int available = q9a_driver_call(&devices.sink, AUDIO_GET, Q9A_SS_SND_OUTPUTS, 0);
        if (available <= 0 || !(available & output)) return -Q9_ERR_NOTRDY;
    }
    if (fault && !q9a_driver_call(&devices.sink, Q9D_CONTROL, 0, 0))
        fault = 0;
    if (fault) return fault;

    unsigned requested = output ? (unsigned)output : saved_output;
    if (requested) {
        int current = q9a_driver_call(&devices.sink, AUDIO_GET, Q9A_SS_SND_OUTPUT, 0);
        if (current < 0) return current;
        if (requested != (unsigned)current) {
            if (route_busy()) return -Q9_ERR_DEVBSY;
            int error = select_route(requested);
            if (error) return error;
            if (output && !saved_output) saved_output = current;
        }
        if (!output) saved_output = 0;
    }
    int stream = q9a_driver_call(&devices.mixer, AUDIO_OPEN, request->group, request->gain);
    if (stream >= 0 && output) named_paths |= UINT32_C(1) << stream;
    return stream;
}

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
        fault = 0;
        saved_output = 0;
        named_paths = 0;
        return 0;
    }
    if (op == AUDIO_OPEN)
        return a && b == sizeof(struct audio_open) ? open_stream((const void *)a) : -225;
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
                if (named_paths ||
                    q9a_driver_call(&devices.mixer, AUDIO_USERS, 0, 0) > 1 ||
                    q9a_driver_call(&devices.mixer, Q9D_STATUS, 0, 0) ||
                    q9a_driver_call(&devices.sink, Q9D_TX_FLUSH, 0, 0) > 0)
                    return -250;
            }
            return op == AUDIO_SET ? select_route(p->value) :
                q9a_driver_call(&devices.sink, AUDIO_GET, p->code, 0);
        }
    }
    if (fault && op == AUDIO_CLOSE) {
        const struct audio_param clear = {Q9A_SS_SND_CLEAR, 0};
        q9a_driver_call(&devices.mixer, AUDIO_SET, a, (uintptr_t)&clear);
    }
    if (fault && op != AUDIO_CLOSE)
        return fault;
    int64_t result = q9a_driver_call(&devices.mixer, op, a, b);
    if (op == AUDIO_CLOSE && !result && a < AUDIO_PATHS)
        named_paths &= ~(UINT32_C(1) << a);
    return result;
}
