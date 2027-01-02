#ifndef Q9_AUDIO_H
#define Q9_AUDIO_H
#include "../../include/q9driver.h"
#include "../../include/q9sound.h"
#define AUDIO_FRAMES 480u
#define AUDIO_PATHS 32
#define AUDIO_CAPACITY 4096u
enum { AUDIO_OPEN = 100, AUDIO_CLOSE, AUDIO_GET, AUDIO_SET, AUDIO_MIX, AUDIO_GAIN, AUDIO_USERS };
struct audio_links {
    struct q9a_driver_instance mixer, sink;
};
struct audio_open {
    const char *name;
    unsigned group, gain;
};
struct audio_param {
    unsigned code, value;
};
struct audio_block {
    int16_t samples[AUDIO_FRAMES][2];
};
#endif
