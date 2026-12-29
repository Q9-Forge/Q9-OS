/* Included after the host substitutions for the window and display commands. */
#include <stdlib.h>
#define q9a_program graphics_demo
#include "wgfx/wgfx.c"
#undef q9a_program

/* Compare in-place copies to a snapshot, including clipped edges and overlap. */
static void blit_test(void)
{
    struct surface *s = &surfaces[1];
    static const unsigned cases[][6] = {
        {0,0,100,3,1,0}, {1,0,100,3,0,0}, {0,0,319,199,1,1}, {1,1,319,199,0,0},
        {317,198,20,6,2,4}, {2,4,20,6,317,198}, {320,0,1,1,0,0}, {0,0,1,1,0,200},
        {0,0,0,1,1,1}, {0,0,321,1,1,1}, {2,3,7,7,2,3}
    };
    static uint8_t expected[64000];
    for (unsigned k=0;k<sizeof cases/sizeof cases[0];++k) {
        const unsigned *c=cases[k];
        unsigned x=c[0],y=c[1],w=c[2],h=c[3],dx=c[4],dy=c[5];
        uint8_t copy[]={27,0x7d,x>>8,x,y,w>>8,w,h,dx>>8,dx,dy};
        for (unsigned i=0;i<64000;i++) expected[i]=s->back[i]=s->front[i]=(i+i/320)&15;
        if (w<=320 && h<=200)
            for (unsigned j=0;j<h && y+j<200 && dy+j<200;j++)
                for (unsigned i=0;i<w && x+i<320 && dx+i<320;i++)
                    expected[(dy+j)*320+dx+i]=s->front[(y+j)*320+x+i];
        send(1,(const char *)copy,9);
        send(1,(const char *)copy+9,2);
        assert(!memcmp(s->back,expected,64000));
        for (unsigned i=0;i<64000;i++) assert(s->front[i]==((i+i/320)&15));
        SEND(1,"\033\172");
        assert(!memcmp(s->front,expected,64000));
    }
    /* G1 masks both the key and incoming indices. Copy unpresented pixels. */
    SEND(1,"\033\163\003\033\172\033\176\000\000\000\000\003\001\020\000");
    assert(s->remaining==2 && !s->x1);
    SEND(1,"\025\020");
    assert(s->x0==1 && s->x1==2 && s->back[1]==5 && s->front[1]==3);
    SEND(1,"\033\175\000\000\000\000\003\001\000\004\000\033\172");
    assert(s->front[4]==3 && s->front[5]==5 && s->front[6]==3);
    /* Opaque uploads must reset the key. Transparent pixels never dirty a row. */
    SEND(1,"\033\171\000\000\000\000\001\001\000\033\172");
    assert(!s->front[0]);
    SEND(1,"\033\176\000\000\000\000\002\001\017\377\017");
    assert(!s->x1 && !s->remaining);
    SEND(1,"\033\161\002\033\176\001\076\307\000\003\002\377\377\033");
    assert(s->remaining==4);
    SEND(1,"\172\015\033\172\033\172");
    assert(!s->remaining && !s->front[63998] && s->front[63999]==27 && !s->x1);
    puts("PASS overlap-safe copies, sprite keys, dirty bounds and clipped split payloads");
}

static void graphics_test(void)
{
    assert(!graphics_demo(""));
    const char *preview = getenv("Q9A_GRAPHICS_PREVIEW");
    if (preview) {
        FILE *file = fopen(preview, "wb");
        assert(file);
        fprintf(file, "P6\n1024 768\n255\n");
        for (unsigned y = 0; y < 768; ++y)
            for (unsigned x = 0; x < 1024; ++x) {
                uint32_t c = pixels[y][x];
                fputc(c >> 16, file);
                fputc(c >> 8, file);
                fputc(c, file);
            }
        assert(!fclose(file));
    }
    assert(!windows[0].reverse && !windows[0].style && windows[0].visible);
    assert(layout == GRID && focus == 0 && !surfaces[0].mode && !surfaces[3].mode);
    assert(surfaces[1].mode == 1 && surfaces[2].mode == 2);
    /* 496x352 content, 469x352 image centered between black bars. */
    assert(!pixels[16][520] && pixels[16][533] == 0x27215a);
    assert(pixels[576][256] == 0x0b1129);
    assert(pixels[100][600] && pixels[560][120]);
    assert(!surfaces[1].remaining && !surfaces[2].remaining);
    hot(59);
    keypress(0, 58);
    q9a_driver_dispatch(0, Q9D_POLL, 0, 0);
    for (const char *p = "\033[11~"; *p; ++p)
        assert(q9a_driver_dispatch(0, Q9D_READ, 0, 1) == *p);
    hot(40);
    assert(layout == FULL && pixels[0][0] == 0x27215a);
    hot(40);
    assert(pixels[16][533] == 0x27215a);
    SEND(1, "\033\162\001\144\145\146\033\163\001");
    hot(58);
    assert(pixels[16][533] == 0x27215a); /* unpresented palette and pixels */
    SEND(1, "\033\172");
    assert(pixels[16][533] == 0x646566 && pixels[367][1001] == 0x646566);
    struct surface *surface = &surfaces[1];
    SEND(1, "\033\146\033\147\000\024\024W\017");
    assert(surface->pending_labels == 1 && !surface->label_count);
    SEND(1, "\033\172");
    assert(surface->label_count == 1 && surface->front[20 * WM_WIDTH + 20] == 1);
    unsigned foreground = 0, antialias = 0;
    for (unsigned y = 52; y < 73; ++y)
        for (unsigned x = 563; x < 575; ++x) {
            uint32_t rgb = pixels[y][x];
            foreground += rgb == surface->palette[15];
            antialias += rgb != surface->palette[15] && rgb != 0x646566;
        }
    assert(foreground && antialias);
    memcpy(incremental, pixels, sizeof pixels);
    redraw();
    assert(!memcmp(incremental, pixels, sizeof pixels));
    SEND(1, "\033\146\033\172");
    assert(!surface->label_count);
    for (unsigned y = 52; y < 73; ++y)
        for (unsigned x = 563; x < 575; ++x)
            assert(pixels[y][x] == 0x646566);
    screen.rgb_bytes = 1;
    redraw();
    assert(pixels[16][533] == 0x666564 && pixels[367][1001] == 0x666564);
    screen.rgb_bytes = 0;
    redraw();
    assert(pixels[16][533] == 0x646566);
    SEND(1, "\033\164\000\000\000\022\033\172");
    assert(pixels[16][533] == surfaces[1].palette[2] && pixels[16][535] == 0x646566);
    SEND(1, "\033\171\000\000\000\000\003\001\000");
    SEND(2, "\033\163\377\033\172");
    SEND(1, "\033\015\033\172");
    assert(!surfaces[1].remaining && surfaces[1].front[1] == 11 && surfaces[1].front[2] == 13);
    assert(surfaces[2].front[0] == 255);
    /* Clip a raw block across the lower right corner, then reject invalid dimensions. */
    SEND(1, "\033\171\001\077\307\000\002\002\007\010\011\012\033\172");
    assert(surfaces[1].front[63999] == 7 && surfaces[1].front[0] == 0);
    SEND(1, "\033\171\000\000\000\001\101\310");
    assert(!surfaces[1].remaining);
    SEND(1, "\033\163\000\033\174\000\000\000\002\033\172");
    assert(surfaces[1].front[63999] == 2);
    SEND(1, "\033\166\000\012\012\000\024\024\003\033\174\000\017\017\004");
    SEND(1, "\033\170\000\000\000\005\005\033\172");
    assert(surfaces[1].front[15 * 320 + 15] == 4 && surfaces[1].front[15 * 320 + 10] == 3);
    assert(surfaces[1].front[5] == 5 && surfaces[1].front[6] == 2);
    /* Move a text window across the graphics. A present must respect z-order. */
    assert(!window_command("/w4 75 3 32 12"));
    SEND(3, "\033\063\000\014Text");
    assert(!pixels[96][640]);
    SEND(1, "\033\163\001\033\172");
    assert(!pixels[96][640]);
    SEND(3, "\033\044");
    assert(pixels[96][640] == 0x646566);
    hot(10);
    hot(59);
    assert(!window_command("/w2 text"));
    SEND(1, "\014Saved");
    assert(!window_command("/w2 g2"));
    SEND(1, "\033\163\017\033\172\033\171\000\000\000\001\100\310");
    assert(surfaces[1].remaining == 64000 && pixels[100][600] == 0xffffff);
    hot(23);
    assert(!surfaces[1].remaining && !surfaces[1].mode && shadow[1][65].glyph == 'S');
    assert(!pixels[100][600]);
    assert(!window_command("/w2 g1"));
    /* Accept the full frame and its trailing Present in one raw write. */
    static uint8_t frame[8+64000+2]={27,0x79,0,0,0,1,64,200};
    for (unsigned i=0;i<64000;i++) frame[8+i]=i;
    frame[64008]=27;
    frame[64009]=0x7a;
    send(1,(const char *)frame,sizeof frame);
    assert(!surfaces[1].remaining && !windows[1].prefix);
    for (unsigned i=0;i<64000;i++) assert(surfaces[1].front[i]==(i&15));
    blit_test();
    puts("PASS mixed graphics, palettes, clipping, flood fill, overlap, restore and interrupted transfers");
}
