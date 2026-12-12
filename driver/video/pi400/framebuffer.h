/* Text framebuffer with optional fixed-viewport character cache. */
#ifndef Q9_FRAMEBUFFER_H
#define Q9_FRAMEBUFFER_H
#include <stdint.h>
struct q9_framebuffer {
    volatile uint32_t *pixels;
    unsigned int width,height,pitch,column,row,origin,panning,cursor_visible;
    unsigned int rgb_bytes; /* Scanout uses R,G,B,X instead of B,G,R,X. */
    unsigned char *cells;
    void *context;
    int (*offset)(void *,unsigned int,unsigned int *);
};
void q9_fb_init(struct q9_framebuffer *,volatile uint32_t *,unsigned int,unsigned int,
                unsigned int,unsigned int,void *,int (*)(void *,unsigned int,unsigned int *));
void q9_fb_cache(struct q9_framebuffer *,unsigned char *,unsigned int);
void q9_fb_cursor(struct q9_framebuffer *,int);
void q9_fb_put(struct q9_framebuffer *,unsigned char);
#endif
