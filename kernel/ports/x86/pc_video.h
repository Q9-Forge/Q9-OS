// PC BIOS to scpc handoff in conventional RAM, outside the USB staging buffer
// (0x1000..0x4fff), stack, bootstrap and E820 tables. Never allocated by Q9.
#pragma once
#include <stdint.h>

#define PC_VIDEO ((struct pc_video *)0x5000)
/* The native x86-64 loader publishes a copy inside its reserved image. */
#define PC_X64_VIDEO ((struct pc_video *)0x1ff000)
#define PC_VIDEO_MAGIC 0x31424651U

struct pc_video {
    uint32_t magic, base, pitch, width, height;
};

static inline int pc_video_valid(const struct pc_video *v)
{
    /* Firmware can supply its native panel mode independently of the
     * bootloader's mode preferences. Validate the framebuffer geometry. */
    return v->width >= 1024 && v->width <= 4096 &&
           v->height >= 768 && v->height <= 2160 &&
           v->pitch >= v->width * 4 && v->pitch <= 16384 && !(v->pitch & 3) &&
           v->base >= 0x1000000 && !(v->base & 3) &&
           v->base <= UINT32_MAX - v->height * v->pitch;
}
