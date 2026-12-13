#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../../../../driver/video/pi400/framebuffer.h"
struct display { unsigned actual,calls,fail; int clamp; };
static int offset(void *ctx,unsigned y,unsigned *actual) {
    struct display *d=ctx;
    if(++d->calls==d->fail) { if(d->clamp) d->actual=0; *actual=d->actual;return 0; }
    *actual=d->actual=y;return 1;
}
static void trial(unsigned fail,int clamp,unsigned height) {
    enum { width=40,pitch=43 };
    uint32_t *a=malloc(pitch*height*2*4),*b=malloc(pitch*height*4);
    for(unsigned i=0;i<pitch*height*2;i++) a[i]=0xabcdef;
    for(unsigned i=0;i<pitch*height;i++) b[i]=0xabcdef;
    struct q9_framebuffer fast,reference;struct display d={0,0,fail,clamp};
    q9_fb_init(&fast,a,width,height,pitch,height*2,&d,offset);
    unsigned char cells[64];
    if(height%16) {
        q9_fb_cache(&fast,cells,sizeof cells);
        assert(fast.cells==cells);
    }
    q9_fb_init(&reference,b,width,height,pitch,height,0,0);
    const char text[]="hello world\r\nabc\bZ\rY\n1234567890\r\n\n";
    for(unsigned n=0;n<20000;n++) {
        unsigned char c=text[n%(sizeof(text)-1)];
        q9_fb_put(&fast,c);q9_fb_put(&reference,c);
        assert(fast.column==reference.column && fast.row==reference.row);
        for(unsigned y=0;y<height;y++) for(unsigned x=0;x<width;x++)
            assert(a[(d.actual+y)*pitch+x]==b[y*pitch+x]);
    }
    for(unsigned y=0;y<height*2;y++) for(unsigned x=width;x<pitch;x++) assert(a[y*pitch+x]==0xabcdef);
    free(a);free(b);
}
static void cursor_test(void) {
    uint32_t pixels[16*32];struct q9_framebuffer s;
    q9_fb_init(&s,pixels,16,32,16,32,0,0);
    for(unsigned y=0;y<32;y++) for(unsigned x=0;x<16;x++)
        assert(pixels[y*16+x]==((y==14 || y==15) && x<8?0xffffffU:0));
    q9_fb_put(&s,' ');assert(s.column==1 && pixels[14*16]==0 && pixels[14*16+8]==0xffffff);
    q9_fb_put(&s,8);assert(s.column==0 && pixels[14*16]==0xffffff && pixels[14*16+8]==0);
    q9_fb_put(&s,'\n');assert(s.row==1 && pixels[14*16]==0 && pixels[30*16]==0xffffff);
    q9_fb_cursor(&s,0);pixels[30*16]=0x123456;
    q9_fb_cursor(&s,1);assert(pixels[30*16]==(0x123456^0xffffff));
    q9_fb_cursor(&s,1);q9_fb_cursor(&s,0);assert(pixels[30*16]==0x123456);
}
int main(void) {
    cursor_test();
    trial(0,0,17);trial(0,0,65);
    trial(0,0,48);trial(0,0,64);trial(1,0,48);trial(8,0,48);trial(8,1,48);trial(9,1,48);
    struct q9_framebuffer s;uint32_t sentinel=42;
    q9_fb_init(&s,&sentinel,7,16,7,16,0,0);q9_fb_put(&s,'X');assert(sentinel==42);
    puts("Framebuffer cursor and scrolling: wraparound, refused/clamped offsets, padding and bounds passed");
}
