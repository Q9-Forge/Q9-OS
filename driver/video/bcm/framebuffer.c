#include "framebuffer.h"
#include "../common/font8x8_basic.h"
/* XOR underline: removing the cursor restores the underlying glyph exactly. */
void q9_fb_cursor(struct q9_framebuffer *s,int show)
{
    if(!s->pixels || s->cursor_visible==(unsigned)(show!=0)) return;
    unsigned top=s->origin+s->row*16;
    if(s->panning) top%=s->height;
    for(unsigned y=14;y<16;y++) for(unsigned x=0;x<8;x++) {
        unsigned index=(top+y)*s->pitch+s->column*8+x;
        s->pixels[index]^=0xffffff;
        if(s->panning) s->pixels[index+s->height*s->pitch]^=0xffffff;
    }
    s->cursor_visible=(unsigned)(show!=0);
}
void q9_fb_init(struct q9_framebuffer *s,volatile uint32_t *pixels,unsigned int width,
                unsigned int height,unsigned int pitch,unsigned int virtual_height,
                void *context,int (*offset)(void *,unsigned int,unsigned int *))
{
    *s=(struct q9_framebuffer){0};
    if(!pixels || width<8 || height<16 || width>4096 || height>2160 ||
       pitch<width || pitch>16384 || virtual_height<height) return;
    s->pixels=pixels;s->width=width;s->height=height;s->pitch=pitch;
    s->context=context;s->offset=offset;
    s->panning=offset && !(height%16) && virtual_height>=height*2;
    unsigned int lines=height*(s->panning?2:1);
    for(unsigned int y=0;y<lines;y++)
        for(unsigned int x=0;x<width;x++) pixels[y*pitch+x]=0;
    q9_fb_cursor(s,1);
}
/* Attach immediately after init, while the display is still blank. */
void q9_fb_cache(struct q9_framebuffer *s,unsigned char *cells,unsigned int size)
{
    unsigned count=(s->width/8)*(s->height/16);
    if(!s->pixels || s->panning || !cells || size<count) return;
    for(unsigned i=0;i<count;i++) cells[i]=' ';
    s->cells=cells;
}

/* Avoid reads from uncached video memory. Only changed glyph bits need stores. */
static void update_cell(struct q9_framebuffer *s,unsigned row,unsigned col,unsigned char c)
{
    unsigned char *cell=&s->cells[row*(s->width/8)+col];
    unsigned char old=*cell;
    if(old==c) return;
    *cell=c;
    volatile uint32_t *dst=s->pixels+(s->origin+row*16)*s->pitch+col*8;
    for(unsigned y=0;y<8;y++) {
        unsigned bits=(unsigned char)font8x8_basic[c][y];
        unsigned changed=bits^(unsigned char)font8x8_basic[old][y];
        while(changed) {
            unsigned x=__builtin_ctz(changed);
            uint32_t color=(bits>>x)&1?0xffffff:0;
            dst[y*2*s->pitch+x]=color;
            dst[(y*2+1)*s->pitch+x]=color;
            changed&=changed-1;
        }
    }
}
static void clear_row(struct q9_framebuffer *s,unsigned int y)
{
    for(unsigned int n=0;n<16;n++) for(unsigned int x=0;x<s->width;x++)
        s->pixels[(y+n)*s->pitch+x]=0;
}
static void scroll(struct q9_framebuffer *s)
{
    if(s->cells) {
        unsigned rows=s->height/16,cols=s->width/8;
        for(unsigned r=0;r<rows;r++) {
            for(unsigned x=0;x<cols;x++) {
                unsigned char c=r+1<rows?s->cells[(r+1)*cols+x]:' ';
                if(s->cells[r*cols+x]!=c) update_cell(s,r,x,c);
            }
        }
        return;
    }
    unsigned int old=s->origin,actual=old;
    if(s->panning) {
        /* Both copies of the discarded top row become the new blank bottom row.
         * Every scanout window is contiguous, including a wrap to offset zero. */
        clear_row(s,old);clear_row(s,old+s->height);
        unsigned int next=(old+16)%s->height;
        if(s->offset(s->context,next,&actual) && actual==next) {
            s->origin=next;return;
        }
        s->panning=0;
    }
    /* Copy fallback also handles firmware clamping the display offset to zero. */
    unsigned int lines=(s->height/16-1)*16,source=old+16;
    if(actual<=source) {
        for(unsigned int y=0;y<lines;y++) for(unsigned int x=0;x<s->width;x++)
            s->pixels[(actual+y)*s->pitch+x]=s->pixels[(source+y)*s->pitch+x];
    } else {
        for(unsigned int y=lines;y>0;y--) for(unsigned int x=0;x<s->width;x++)
            s->pixels[(actual+y-1)*s->pitch+x]=s->pixels[(source+y-1)*s->pitch+x];
    }
    s->origin=actual;clear_row(s,actual+lines);
}
void q9_fb_put(struct q9_framebuffer *s,unsigned char c)
{
    if(!s->pixels) return;
    q9_fb_cursor(s,0);
    if(c=='\r') s->column=0;
    else if(c=='\n') s->row++;
    else if(c==8) { if(s->column) s->column--; }
    else if(c>=32 && c<128) {
        if(s->cells) update_cell(s,s->row,s->column,c);
        else {
            unsigned int top=s->origin+s->row*16;
            if(s->panning) top%=s->height;
            for(unsigned int y=0;y<16;y++) for(unsigned int x=0;x<8;x++) {
                uint32_t color=(font8x8_basic[c][y/2]>>x)&1?0xffffff:0;
                unsigned int index=(top+y)*s->pitch+s->column*8+x;
                s->pixels[index]=color;
                if(s->panning) s->pixels[index+s->height*s->pitch]=color;
            }
        }
        if(++s->column>=s->width/8) { s->column=0;s->row++; }
    }
    if(s->row>=s->height/16) { scroll(s);s->row=s->height/16-1; }
    q9_fb_cursor(s,1);
}
