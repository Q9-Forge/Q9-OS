// The BIOS owns mode selection. Only pass a verified XRGB8888 linear
// framebuffer to scpc. The VBE scratch area is reused after serial_boot.
#include "../../../kernel/ports/x86/pc_video.h"
#include "e820.h"

extern int vbe_list(void);
extern int vbe_query(unsigned mode);
extern int vbe_set(unsigned mode);
extern uint32_t map_length, video_request;

static uint16_t word(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static int usable(const struct pc_video *v)
{
    if (!pc_video_valid(v)) return 0;
    const struct mb_range *map = (const struct mb_range *)MB_MAP;
    for (unsigned i = 0; i < map_length / sizeof(*map); ++i)
        if (map[i].base < v->base + v->pitch * v->height &&
            map[i].base + map[i].length > v->base)
            return 0;
    return 1;
}

static int select_mode(struct pc_video *v, unsigned width, unsigned height)
{
    const uint16_t *modes = (const uint16_t *)0x5200;
    uint8_t *m = (uint8_t *)0x5400;
    for (unsigned i = 0; i < 256 && modes[i] != 0xffff; ++i) {
        unsigned mode = modes[i];
        for (unsigned j = 0; j < 256; ++j) m[j] = 0;
        if (mode > 0x1ff || !vbe_query(mode)) continue;
        // Supported, color, graphics, linear, single plane, direct color.
        if ((word(m) & 0x99) != 0x99 || m[24] != 1 || m[25] != 32 || m[27] != 6)
            continue;
        unsigned linear = word((uint8_t *)0x1004) >= 0x300 && word(m + 50);
        const uint8_t *rgb = m + (linear ? 54 : 31);
        if (word(rgb) != 0x1008 || word(rgb+2) != 0x0808 || word(rgb+4) != 8)
            continue;
        v->width = word(m + 18);
        v->height = word(m + 20);
        if (v->width != width || v->height != height) continue;
        v->pitch = word(m + (linear ? 50 : 16));
        v->base = word(m + 40) | ((uint32_t)word(m + 42) << 16);
        if (!usable(v)) continue;
        if (vbe_set(mode)) {
            v->magic = PC_VIDEO_MAGIC;
            return 1;
        }
    }
    return 0;
}

void video_init(void)
{
    struct pc_video *v = PC_VIDEO;
    v->magic = 0;
    if (video_request != PC_VIDEO_MAGIC || !vbe_list()) return;
#ifdef Q9_PC_WIDESCREEN
    if (select_mode(v, 1920, 1080)) return;
#endif
    (void)select_mode(v, 1024, 768);
}
