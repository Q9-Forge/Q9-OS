/* Play signed PCM WAVs, or an ascending test melody with no file. */
#include <programs/user.h>
static int output, input;
static int failure(const char *what, int rc)
{
    put("play: ");
    put(what);
    if (rc < 0) {
        put(" (error ");
        number(-rc);
        put(")");
    }
    put("\r\n");
    return -1;
}
static unsigned char buffer[3840];
static unsigned le16(const unsigned char *b) { return b[0] | (b[1] << 8); }
static uint32_t le32(const unsigned char *b) { return le16(b) | ((uint32_t)le16(b + 2) << 16); }
static int read_exact(unsigned n)
{
    for (unsigned done = 0; done < n;) {
        int got = call3(Q9A_I_READ, input, (uintptr_t)(buffer + done), n - done).value;
        if (got <= 0)
            return 0;
        done += got;
    }
    return 1;
}
static int write_pcm(const void *p, unsigned n)
{
    for (unsigned retry = 0; retry < 200; retry++) {
        int result = call3(Q9A_I_WRITE, output, (uintptr_t)p, n).value;
        if (result == (int)n)
            return 1;
        if (result != -246)
            return failure("write failed", result);
        call(Q9A_SLEEP, 2, 0);
    }
    return failure("output timed out", 0);
}
static int melody(int save)
{
    static const unsigned freq[] = {392, 494, 587, 784, 740, 587, 494, 440, 392, 494, 587, 784};
    unsigned notes = save ? sizeof freq / sizeof freq[0] : 4;
    int16_t samples[480];
    if (save) {
        /* The target is little endian. Mono 16-bit PCM, 20 blocks per note. */
        uint32_t size = notes * 20 * sizeof samples;
        uint32_t header[] = {0x46464952, size + 36, 0x45564157, 0x20746d66, 16,  0x00010001,
                             24000,      48000,     0x00100002, 0x61746164, size};
        if (write_pcm(header, sizeof header) < 0)
            return -1;
    } else {
        int rc = call3(Q9A_I_SETSTT, output, Q9A_SS_SND_FORMAT, Q9A_SND_FORMAT(24000, 1)).value;
        if (rc < 0)
            return failure("cannot set audio format", rc);
    }
    for (unsigned note = 0; note < notes; note++) {
        unsigned phase = 0;
        for (unsigned k = 0; k < 20; k++) {
            for (unsigned i = 0; i < 480; i++) {
                phase = (phase + freq[note]) % 24000;
                int level = phase < 12000 ? (int)phase - 6000 : 18000 - (int)phase;
                samples[i] = level * (int)(k == 0 ? i : k >= 18 ? (19 - k) * 240 : 480) / 960;
            }
            if (write_pcm(samples, sizeof samples) < 0)
                return -1;
        }
    }
    return 1;
}
static int wav(void)
{
    if (!read_exact(12) || le32(buffer) != 0x46464952 || le32(buffer + 8) != 0x45564157)
        return 0;
    uint32_t left = le32(buffer + 4);
    if (left < 4)
        return 0;
    left -= 4;
    unsigned stride = 0;
    while (left >= 8 && read_exact(8)) {
        uint32_t tag = le32(buffer), n = le32(buffer + 4);
        left -= 8;
        if (n > left || (n & 1) > left - n)
            return 0;
        left -= n + (n & 1);
        if (tag == 0x20746d66) {
            if (n < 16 || !read_exact(16) || le16(buffer) != 1 || le16(buffer + 14) != 16)
                return 0;
            unsigned ch = le16(buffer + 2), hz = le32(buffer + 4);
            if (hz > 48000 || hz < 8000 || !ch || ch > 2 || le16(buffer + 12) != 2 * ch)
                return 0;
            stride = 2 * ch;
            int rc = call3(Q9A_I_SETSTT, output, Q9A_SS_SND_FORMAT, Q9A_SND_FORMAT(hz, ch)).value;
            if (rc < 0)
                return failure("cannot set audio format", rc);
            n -= 16;
        } else if (tag == 0x61746164) {
            if (!stride || !n || n % stride)
                return 0;
            while (n) {
                unsigned part = n > sizeof buffer ? sizeof buffer : n;
                if (!read_exact(part))
                    return failure("truncated WAV or read error", 0);
                if (write_pcm(buffer, part) < 0)
                    return -1;
                n -= part;
            }
            return 1;
        }
        n += n & 1;
        while (n) {
            unsigned part = n > sizeof buffer ? sizeof buffer : n;
            if (!read_exact(part))
                return 0;
            n -= part;
        }
    }
    return 0;
}
static const char *output_name(unsigned bit)
{
    if (bit == Q9A_SND_HDMI) return "hdmi";
    if (bit == Q9A_SND_PHONES) return "phones";
    if (bit == Q9A_SND_SPEAKER) return "speaker";
    if (bit == Q9A_SND_LINEOUT) return "lineout";
    return "auto";
}
static int list_outputs(void)
{
    int outputs = call(Q9A_I_GETSTT, output, Q9A_SS_SND_OUTPUTS).value;
    int connected = call(Q9A_I_GETSTT, output, Q9A_SS_SND_CONNECTED).value;
    int active = call(Q9A_I_GETSTT, output, Q9A_SS_SND_OUTPUT).value;
    if (outputs < 0 || connected < 0 || active < 0)
        return failure("cannot query outputs", outputs < 0 ? outputs : connected < 0 ? connected : active);
    for (unsigned bit = 1; bit <= Q9A_SND_LINEOUT; bit <<= 1) {
        if (!(outputs & bit)) continue;
        put(output_name(bit));
        if (connected & bit) put(" connected");
        if ((unsigned)active == bit) put(" active");
        put("\r\n");
    }
    return 0;
}
int q9a_program(const char *args)
{
    while (*args == ' ')
        args++;
    if (args[0] == '-' && args[1] == 'w' && (args[2] == ' ' || !args[2])) {
        args += 2;
        while (*args == ' ')
            args++;
        if (!*args) {
            put("Usage: play -w filename.wav\r\n");
            return 1;
        }
        output = call(Q9A_I_CREATE, (uintptr_t)args, 2 | Q9A_MODE_EXCL).value;
        if (output < 0) {
            failure("cannot create sample WAV", output);
            return 1;
        }
        int ok = melody(1);
        int rc = call(Q9A_I_CLOSE, output, 0).value;
        if (rc < 0)
            failure("cannot close sample WAV", rc);
        return ok < 0 || rc < 0;
    }
    int list = args[0]=='-' && args[1]=='l' && (!args[2] || args[2]==13);
    unsigned route = 0;
    int select = args[0]=='-' && args[1]=='o' && (args[2]==' ' || !args[2]);
    if (select) {
        args += 2;
        while (*args == ' ') args++;
        const char *start = args;
        while (*args && *args != ' ' && *args != 13) args++;
        for (; route <= Q9A_SND_LINEOUT; route = route ? route<<1 : 1) {
            const char *name = output_name(route);
            const char *p = start;
            while (p < args && *name == *p) { name++; p++; }
            if (p == args && !*name) break;
        }
        if (route > Q9A_SND_LINEOUT) {
            put("Usage: play -o auto|hdmi|phones|speaker|lineout [filename.wav]\r\n");
            return 1;
        }
        while (*args == ' ') args++;
    }
    int file = !list && *args && *args != 13;
    if (file) {
        input = call(Q9A_I_OPEN, (uintptr_t)args, 1).value;
        if (input < 0) {
            put("play: cannot open ");
            put(args);
            put(" (error ");
            number(-input);
            put(")\r\n");
            return 1;
        }
    }
    output = call(Q9A_I_OPEN, (uintptr_t)"/snd", 2).value;
    if (output < 0) {
        if (file)
            call(Q9A_I_CLOSE, input, 0);
        failure("cannot open /snd", output);
        return 1;
    }
    if (list || select) {
        int rc = list ? list_outputs() :
            (int)call3(Q9A_I_SETSTT, output, Q9A_SS_SND_OUTPUT, route).value;
        if (list || rc < 0) {
            if (file) call(Q9A_I_CLOSE, input, 0);
            call(Q9A_I_CLOSE, output, 0);
            if (!list) failure("cannot select output", rc);
            return rc < 0;
        }
    }
    int ok = file ? wav() : melody(0);
    if (!ok)
        failure("invalid WAV (expected 16-bit mono/stereo PCM at 8000-48000 Hz)", 0);
    for (unsigned k = 0; ok > 0; k++) {
        int left = call(Q9A_I_GETSTT, output, Q9A_SS_SND_PENDING).value;
        if (!left)
            break;
        if (left < 0 || k == 200) {
            ok = failure("audio drain failed", left);
            break;
        }
        call(Q9A_SLEEP, 2, 0);
    }
    if (file)
        call(Q9A_I_CLOSE, input, 0);
    call(Q9A_I_CLOSE, output, 0);
    return ok <= 0;
}
