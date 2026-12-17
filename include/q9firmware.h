#pragma once
/* Borrowed only for the duration of Q9D_PROBE. Paths are relative to /dd. */
struct q9_firmware_source {
    unsigned (*read)(const char *path,void *destination,unsigned capacity);
    unsigned char *scratch;
    unsigned capacity;
};
