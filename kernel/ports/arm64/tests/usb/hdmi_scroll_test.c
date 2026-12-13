/* Model firmware that accepts pan requests but keeps scanning page zero. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../../../../driver/video/pi400/framebuffer.h"

enum { width=1024, height=768, pitch=1032, line=pitch*16 };
static uint32_t pixels[2*height*pitch], previous[height*pitch];

static void init_display(struct q9_framebuffer *s,volatile uint32_t *address,
                  unsigned w,unsigned h,unsigned stride,unsigned vh,
                  void *ctx,int (*offset)(void *,unsigned,unsigned *))
{
    (void)address;
    q9_fb_init(s,pixels,w,h,stride,vh,ctx,offset);
}
#define q9_fb_init init_display
#include "../../../../../driver/video/pi400/display.c"
#undef q9_fb_init

int q9_pi_mailbox(volatile uint32_t *m)
{
    if(m[2]==0x48003) {
        assert(m[16]==0x48006 && m[19]==1);
        m[11]=2*height; /* Firmware may grant extra virtual rows. */
        m[28]=0x10000000;m[29]=sizeof pixels;m[33]=pitch*4;
    } else if(m[2]==0x10006) {
        m[4]=0x80000008;m[5]=0x10000000;m[6]=sizeof pixels;
    } else if(m[2]==0x48009) m[4]=0x80000008;
    return 1;
}
int main(void)
{
    q9_pi_video_init();
    assert(screen.cells && !screen.panning && screen.rgb_bytes);
    for(unsigned n=0;n<height/16-1;n++) {
        q9_pi_video_put('A'+n%26);q9_pi_video_put('\r');q9_pi_video_put('\n');
    }
    for(unsigned n=0;n<120;n++) {
        memcpy(previous,pixels,sizeof previous);
        q9_pi_video_put('a'+n%26);
        assert(!memcmp(previous,pixels,sizeof previous-line*sizeof *pixels));
        q9_pi_video_put('\r');
        q9_fb_cursor(&screen,0);
        memcpy(previous,pixels,sizeof previous);
        q9_pi_video_put('\n');
        assert(!memcmp(previous+line,pixels,sizeof previous-line*sizeof *pixels));
    }
    puts("Fixed HDMI viewport: 120 consecutive scrolls passed");
}
