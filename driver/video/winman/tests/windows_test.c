/* Exercise real HID translation, compositor and framebuffer code together. */
#include <assert.h>
#include <stdlib.h>
static size_t gp_live;
static int gp_fail;
static void *gp_alloc(size_t size) {
    if (gp_fail) return 0;
    void *p = calloc(1, size);
    if (p) gp_live += size;
    return p;
}
static void gp_free(void *ptr, size_t size) { gp_live -= size; free(ptr); }
#include <stdio.h>
#include <string.h>
#include "../../../usb/host/usb.h"
#include "../../../../manager/bluetooth/hog_input.h"
#include "../../../video/bcm/framebuffer.h"
#include "../../../video/winman/winman.c"
static struct q9_framebuffer screen;
#include "../../../video/common/window_display.h"

static struct q9_usb_bus keyboard;
static struct q9_usb_keyboard keys;
static uint32_t pixels[768][1032];
static unsigned text_blits, text_cells, raster_cells;
static const char *expected_task_label;
static int64_t display(void *ctx, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)ctx;
    if (op == Q9D_RASTER) {
        assert(b == sizeof(struct wm_raster));
        raster_cells += ((const struct wm_raster *)a)->count;
    } else if (op == Q9D_BLIT) {
        assert(b == sizeof(struct wm_span));
        const struct wm_span *span = (const struct wm_span *)a;
        ++text_blits;
        text_cells += span->count;
        if (expected_task_label) {
            assert(span->y == rows - 1 && span->count == 5);
            for (unsigned i = 0; i < span->count; ++i)
                assert(span->cells[i].glyph == expected_task_label[i]);
            expected_task_label = NULL;
        }
    }
    return wm_display_op(op, a, b);
}
static int64_t input(void *ctx, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)ctx;
    (void)a;
    (void)b;
    if (op == Q9D_MOUSE)
        return q9_usb_mouse_event(&keyboard);
    assert(op == Q9D_READ);
    return q9_usb_getchar(&keyboard);
}
static void keypress(unsigned mod, unsigned code)
{
    uint8_t report[8] = {mod, 0, code};
    q9_usb_keyboard_report(&keyboard, &keys, report, 8, 0);
    if (mod || code == 0x9c || code == 0xd8)
        q9_usb_keyboard_repeat(&keyboard, &keys, 501);
    report[2] = 0;
    q9_usb_keyboard_report(&keyboard, &keys, report, 8, 502);
}
static void hot(unsigned code)
{
    keypress(4, code);
    q9a_driver_dispatch(0, Q9D_POLL, 0, 0);
}
static void send(unsigned id, const char *s, unsigned n)
{
    struct q9a_output_span span = {(const uint8_t *)s, n};
    assert(!q9a_driver_dispatch(0, Q9D_WRITE_SPAN, (uintptr_t)&span, id));
}
static void compare_writes(const char *bytes, unsigned n, unsigned expected)
{
    static uint32_t reference[768][1032];
    send(0,"\014",1);
    text_blits = 0;
    for (unsigned i=0;i<n;i++)
        assert(!q9a_driver_dispatch(0,Q9D_WRITE,(uint8_t)bytes[i],0));
    unsigned single = text_blits;
    memcpy(reference,pixels,sizeof pixels);
    send(0,"\014",1);
    text_blits = 0;
    send(0,bytes,n);
    printf("PASS %u bytes: %u -> 1 WINMAN calls, %u -> %u text blits\n",n,n,single,text_blits);
    assert(text_blits == expected && !memcmp(reference,pixels,sizeof pixels));
    send(0,"\014",1);
}
#define SEND(id, s) send(id, s, sizeof(s) - 1)
static void check_size(unsigned w, unsigned h)
{
    assert(q9a_driver_dispatch(0, Q9D_GRID, 0, focus) == (int64_t)(w + (h << 16)));
}
/* Inspect the filled header and one-pixel outline of the upper-left pane. */
static void check_frame(uint32_t color)
{
    unsigned active = focus == 0;
    uint32_t title = pixel_color(active ? 0x28547c : 0x303d51);
    uint32_t surround = pixel_color(windows[0].background[0]);
    for (unsigned y = 0; y < 384; ++y) {
        for (unsigned x = 0; x < 512; ++x) {
            if (y < 16 && x >= 8 && x < 19 * 8)
                continue;
            if (x >= 8 && x < 504 && y >= 16 && y < 368)
                continue;
            uint32_t expected = !x || x == 511 || y == 383 ? color : y < 16 ? chrome_row(title, y) : surround;
            assert(pixels[y][x] == expected);
        }
    }
}
static uint32_t incremental[768][1032];
/* Compare the incremental result to a full composition of the same stack. */
static void check_focus(unsigned id, unsigned expected_raster)
{
    struct rect old = windows[focus].box, next = windows[id].box;
    /* Budget at most both perimeters, two cursors and the covered portion. */
    unsigned budget = 2 * (old.w + old.h + next.w + next.h) - 8 + 2;
    for (unsigned y = next.y; y < next.y + next.h; ++y)
        for (unsigned x = next.x; x < next.x + next.w; ++x)
            budget += owners[y][x] != id;
    text_cells = raster_cells = 0;
    hot(58 + id);
    assert(layout == CUSTOM && focus == id);
    unsigned painted = text_cells + raster_cells;
    printf("PASS focus /w%u: %u text cells and %u graphics cells\n", id+1, text_cells, raster_cells);
    assert(painted <= budget && raster_cells == expected_raster);
    memcpy(incremental, pixels, sizeof pixels);
    redraw();
    assert(!memcmp(incremental, pixels, sizeof pixels));
    text_cells = raster_cells = 0;
    hot(58 + id);
    assert(!text_cells && !raster_cells);
}
#include "window_commands.h"
#include "graphics_test.h"
/* Two bits per pixel in cells of 8x16, 12x32, 24x32, 15x22 and 24x45, and 30x45 for 4K. */
enum { FONT_BYTES = WM_GLYPHS * (32 + 96 + 192 + 88 + 270), UHD_BYTES = WM_GLYPHS * 360 };
static void check_native_font(unsigned columns, unsigned width, unsigned height)
{
    assert(grid(columns) > 0 && cell_width == width && cell_height == height);
    const uint32_t palette[16] = {0x0000ff, 0xff0000};
    const uint32_t shades[] = {0x0000ff, 0x5500aa, 0xaa0055, 0xff0000};
    struct wm_cell cell = {' ', 1, 0};
    unsigned slot = width == 30 ? 6 : height == 22 ? 4 : height == 45 ? 5 :
                    width == 8 ? 1 : width == 12 ? 2 : 3;
    assert(display_cell_pixels());
    struct wm_font_view font = font_view(0xc800 + slot);
    assert(font.width == width && font.height == height && font.format == 0x85);
    struct wm_span span = {0, 0, 1, &cell, palette, font, palette, 0, {0}};
    assert(font.glyphs == WM_GLYPHS);
    for (unsigned i = 0; i < WM_GLYPHS; ++i) {
        cell.glyph = i;
        assert(!blit(&span));
        for (unsigned y = 0; y < height; ++y) {
            uint64_t row = 0;
            unsigned stride = (width + 3) / 4;
            for (unsigned j = 0; j < stride; j++)
                row |= (uint64_t)font.bytes[(i * height + y) * stride + j] << (8 * j);
            for (unsigned x = 0; x < width; ++x)
                assert(screen.pixels[(offset_y + y) * screen.pitch + offset_x + x] ==
                       shades[(row >> (2 * x)) & 3]);
        }
    }
    cell.glyph = 'W';
    cell.style = WM_FRAME_CHROME;
    assert(!blit(&span));
    for (unsigned y = 0; y < height; ++y) {
        uint32_t bg = chrome_row(palette[0], ((y + 1) * 16 - 1) / height);
        const uint32_t chrome[] = {bg, shade(palette[1], bg), shade(bg, palette[1]), palette[1]};
        uint64_t row = glyph_row('W', y, width, &font);
        for (unsigned x = 0; x < width; ++x)
            assert(screen.pixels[(offset_y + y) * screen.pitch + offset_x + x] == chrome[(row >> (2 * x)) & 3]);
    }
    cell.glyph = ' ';
    cell.style = WM_FRAME_LEFT | WM_FRAME_RIGHT | WM_FRAME_BOTTOM;
    assert(!blit(&span));
    for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < width; ++x) {
            unsigned edge = x == 0 || x == width - 1 || y == height - 1;
            assert(screen.pixels[(offset_y + y) * screen.pitch + offset_x + x] == palette[edge]);
        }
    cell.glyph = 255;
    for (unsigned i=0; i<256; ++i) {
        struct drawn cursor = {0,0,1,' ',WM_CURSOR,i+1};
        for (unsigned y=0; y<height; ++y)
            assert(coverage(cursor,y,width,height,&font) == glyph_row(i,y,width,&font));
    }
    cell.style = WM_UNDERLINE;
    assert(!blit(&span));
    assert(screen.pixels[(offset_y + height - 1) * screen.pitch + offset_x + width - 1] == palette[1]);
    cell.style |= WM_CURSOR;
    assert(!blit(&span));
    assert(screen.pixels[(offset_y + height - 1) * screen.pitch + offset_x + width - 1] == palette[0]);
    cell.glyph = ' ';
    cell.style = WM_CURSOR;
    const unsigned shapes[] = {0xb0, 0xb1, 0xf0};
    for (unsigned i=0; i<3; ++i) {
        span.cursor = shapes[i]+1;
        assert(!blit(&span));
        for (unsigned y=0; y<height; ++y)
            for (unsigned x=0; x<width; ++x) {
                unsigned row=y*8/height, col=x*8/width;
                unsigned on = i==2 ? (row==1 || row==3 || row==5) && col<7 :
                                    (col+i*row)%2 == 0;
                assert(screen.pixels[(offset_y + y) * screen.pitch + offset_x + x] == palette[on]);
            }
    }
    span.cursor = 'A'+1;
    assert(!blit(&span));
    cell.style = 0;
    assert(!blit(&span));
    for (unsigned y=0; y<height; ++y)
        for (unsigned x=0; x<width; ++x)
            assert(screen.pixels[(offset_y + y) * screen.pitch + offset_x + x] == palette[0]);
    uint8_t custom[2048] = {0};
    custom[0xb1*8] = 0x40;
    struct wm_font_view face = {custom,8,8,5,1,256};
    struct drawn cursor = {0,0,1,' ',WM_CURSOR,0xb2};
    assert(coverage(cursor,0,8,8,&face)==12);
    face.glyphs = 128;
    assert(coverage(cursor,0,8,8,&face)==0);
    /* A legacy native font starts at space. Never index past its last row. */
    struct wm_font_view legacy = font;
    legacy.bytes += 32 * height * ((width + 3) / 4);
    legacy.glyphs = 95;
    for (unsigned y=0; y<height; ++y) {
        assert(glyph_row('A',y,width,&legacy)==glyph_row('A',y,width,&font));
        assert(!glyph_row(255,y,width,&legacy));
    }
    puts("PASS per-font cursor patterns, custom glyph and text restoration");
}
static void timed_move(int x, int y, unsigned buttons, uint64_t ms)
{
    keyboard.input.motion[keyboard.input.motion_in] = (UINT64_C(1) << 32) | buttons |
        ((unsigned)(uint8_t)x << 8) | ((unsigned)(uint8_t)y << 16);
    keyboard.input.motion_in = (keyboard.input.motion_in + 1) % 32;
    poll_mouse(ms);
}
static void move_mouse(int x, int y, unsigned buttons)
{
    timed_move(x, y, buttons, 0);
}
static void pointer_overlap_test(void)
{
    /* Move by single pixels, change shape, clip and reverse. Compare every
     * frame against a fresh draw on a non-uniform background. */
    static uint32_t saved[768][1032];
    uint8_t art[256];
    for (unsigned i = 0; i < sizeof art; i++)
        art[i] = (uint8_t)(i * 71 + 45);
    for (unsigned y = 0; y < screen.height; y++)
        for (unsigned x = 0; x < screen.width; x++)
            pixels[y][x] = y * 1024 + x;
    memcpy(saved, pixels, sizeof saved);
    for (unsigned n = 0; n < 96; n++) {
        unsigned delta = n < 48 ? n : 95 - n;
        struct wm_pointer p = {grid_cols * cell_width - 48 + delta,
                               grid_rows * cell_height - 48 + delta,
                               n % 7 ? 32 : 16, 32, art};
        assert(!set_pointer(&p));
        for (unsigned y = screen.height - 64; y < screen.height; y++)
            for (unsigned x = screen.width - 96; x < screen.width; x++) {
                unsigned u = x - offset_x - p.x, v = y - offset_y - p.y;
                unsigned ink = u < p.width && v < p.height ? ink_at(art, v * p.width + u) : 0;
                assert(pixels[y][x] == (ink ? pointer_color(ink, saved[y][x]) : saved[y][x]));
            }
    }
    erase_pointer();
    assert(!memcmp(pixels, saved, sizeof saved));
    puts("PASS 96 overlapping moves with clipping, inversion, resizing and exact restore");
}
static void resize_test(void)
{
    struct window *w = &windows[1];
    unsigned x = w->box.x, y = w->box.y;
    SEND(1, "\033\053\314\002\206\000\010\000\001\000\002\252\377");
    SEND(1, "\014Hello\r\nWorld");
    move_mouse((int)((x+15)*cw) - (int)mouse.x, (int)((y+7)*ch) - (int)mouse.y, 0);
    assert(mouse.window == 2 && overlay.width == 8);
    move_mouse(0, 0, 1);
    assert(drag == 1 && resizing);
    windows[3].protect = 1;
    move_mouse(8, 0, 1);
    assert(w->box.w == 16);
    windows[3].protect = 0;
    move_mouse(-8, 0, 1);
    move_mouse(-120, -112, 1);
    assert(w->box.w == 4 && w->box.h == 3 && w->row == 0 && w->col < 2);
    assert(owners[y+7][x+15] != 1);
    move_mouse(120, 112, 1);
    assert(w->box.w == 16 && w->box.h == 8);
    assert(w->text[0][0].glyph == 'H' && w->text[1][4].glyph == 'd');
    move_mouse(0, 0, 0);
    assert(drag == WM_COUNT);
    graphics_mode(1, 1);
    surfaces[1].back[0] = 3;
    dirty_all(&surfaces[1]);
    present(1);
    move_mouse(0, 0, 1);
    move_mouse(16, -16, 1);
    assert(w->box.w == 18 && w->box.h == 7 && surfaces[1].front[0] == 3);
    assert(w->box.x == x && w->box.y == y && owners[y+6][x+17] == 1);
    struct rect before = window_pixels(w);
    move_mouse(3, 5, 1);
    struct rect after = window_pixels(w);
    assert(after.x == before.x && after.y == before.y);
    assert(after.w == before.w + 3 && after.h == before.h + 5);
    assert(w->box.w == 18 && w->box.h == 7); /* Whole text cells. */
    unsigned title_control_x = after.x + after.w - 3 * cw;
    assert(!button_at_pixel(1, after, title_control_x - 1));
    assert(button_at_pixel(1, after, title_control_x) == 'X');
    unsigned border_x = offset_x + after.x + after.w - 1;
    unsigned middle_y = offset_y + after.y + after.h / 2;
    assert(pixels[middle_y][border_x] == pixel_color(frame_edge(1)));

    /* Check the resized graphics mapping on screen and under the mouse. */
    for (unsigned yy = 0; yy < WM_HEIGHT; ++yy)
        for (unsigned xx = 0; xx < WM_WIDTH; ++xx)
            surfaces[1].back[yy * WM_WIDTH + xx] = 1 + (xx + yy) % 14;
    dirty_all(&surfaces[1]);
    present(1);
    struct rect canvas = canvas_pixels(w);
    unsigned vw, vh;
    wm_fit_canvas(canvas.w, canvas.h, &vw, &vh);
    unsigned px = canvas.x + (canvas.w - vw) / 2 + vw / 3;
    unsigned py = canvas.y + (canvas.h - vh) / 2 + vh / 4;
    unsigned sx = (vw / 3) * WM_WIDTH / vw, sy = (vh / 4) * WM_HEIGHT / vh;
    assert(pixels[offset_y + py][offset_x + px] == defaults[1 + (sx + sy) % 14]);
    unsigned saved_drag = drag, saved_x = mouse.x, saved_y = mouse.y;
    drag = WM_COUNT;
    mouse.x = px;
    mouse.y = py;
    struct q9a_canvas_mouse hit = canvas_mouse(1);
    assert(hit.inside && hit.x == sx && hit.y == sy);
    mouse.x = saved_x;
    mouse.y = saved_y;
    drag = saved_drag;
    memcpy(incremental, pixels, sizeof pixels);
    redraw();
    assert(!memcmp(incremental, pixels, sizeof pixels));
    move_mouse(-3, -5, 1);
    memcpy(incremental, pixels, sizeof pixels);
    redraw();
    assert(!memcmp(incremental, pixels, sizeof pixels));
    move_mouse(0, 0, 0);
    move_mouse(-16, 0, 0);
    assert(overlay.width == 4 && w->box.w == 18);
    graphics_mode(1, 0);
    SEND(1, "\033\052\314\002");
    puts("PASS corner resize, minimum size, cursor selection, preserved text and graphics");
}
static void desktop_test(void)
{
    cascade();
    select_window(1);
    struct window *w=&windows[1];
    struct rect b=w->box;
    struct q9a_session info={"q9sh",7,100,0,1};
    assert(!q9a_driver_dispatch(0,Q9D_SESSION,(uintptr_t)&info,1));
    assert(!memcmp(w->program,"q9sh",4));
    unsigned close_x = offset_x + (b.x + b.w - 3) * cell_width;
    unsigned title_y = offset_y + b.y * cell_height;
    assert(pixels[title_y][close_x] == chrome_row(0xa13f57, 0));
    assert(pixels[title_y + 10][close_x] == 0xa13f57);
    assert(pixels[title_y + 5][close_x + 1] == 0xf0f5fa);
    mouse.y=8;
    title_press(1,(b.x+6)*cw,b.y*ch+8,1000);
    drag=WM_COUNT;
    title_press(1,(b.x+6)*cw,b.y*ch+8,1300);
    assert(w->maximized && w->box.w==cols && w->box.h==rows);
    title_press(1,6*cw,8,2000);
    title_press(1,6*cw,8,2170);
    assert(!w->maximized && !memcmp(&b,&w->box,sizeof b));
    for(unsigned edge=1;edge<=10;edge++) {
        if(edge==3 || edge==7) continue;
        unsigned x=edge&1?b.x:edge&2?b.x+b.w-1:b.x+5;
        unsigned y=edge&4?b.y:edge&8?b.y+b.h-1:b.y+4;
        mouse.y=y*ch;
        title_press(1,x*cw,y*ch,3000);
        assert(drag==1 && resizing==edge);
        struct rect before = window_pixels(w);
        drag_window(x * cw + 1, y * ch + 1);
        struct rect after = window_pixels(w);
        assert(after.x == before.x + !!(edge & LEFT_EDGE));
        assert(after.y == before.y + !!(edge & TOP_EDGE));
        assert(after.w == before.w + !!(edge & RIGHT_EDGE) - !!(edge & LEFT_EDGE));
        assert(after.h == before.h + !!(edge & BOTTOM_EDGE) - !!(edge & TOP_EDGE));
        drag_window((x+1)*cw,(y+1)*ch);
        assert(w->box.w==b.w+(edge&2?1:0)-(edge&1?1:0));
        assert(w->box.h==b.h+(edge&8?1:0)-(edge&4?1:0));
        drag_window(x*cw,y*ch);
        drag=WM_COUNT;
        assert(!memcmp(&w->box,&b,sizeof b));
    }
    for (unsigned right = 7; right <= 15; right += 2) {
        assert(!button(1, b.w - right));
        unsigned x = offset_x + (b.x + b.w - right) * cell_width;
        assert(pixels[title_y][x] == chrome_row(0x28547c, 0));
        assert(pixels[title_y + 10][x] == 0x28547c);
    }
    assert(!q9a_driver_dispatch(0,Q9D_SESSION,(uintptr_t)&info,1) && info.volume==100);
    title_control(1,'_');
    assert(!shown(1) && focus!=1 && task_at(0)==1);
    select_window(task_at(0));
    assert(shown(1) && focus==1 && task_at(0)==WM_COUNT);
    title_control(0, '_');
    expected_task_label = " /w1 ";
    task_strip();
    assert(!expected_task_label);
    select_window(task_at(0));
    select_window(1);
    keypress(4,43);
    q9a_driver_dispatch(0,Q9D_POLL,0,4000);
    assert(switch_until && focus==2);
    q9a_driver_dispatch(0,Q9D_POLL,0,5000);
    assert(!switch_until);
    assert(button(0,windows[0].box.w-3)==0);
    title_control(1,'X');
    info.generation++;
    assert(!q9a_driver_dispatch(0,Q9D_SESSION,(uintptr_t)&info,1) && !info.signal);
    title_control(1,'X');
    assert(!q9a_driver_dispatch(0,Q9D_SESSION,(uintptr_t)&info,1) && info.signal==Q9A_S_QUIT);
    assert(!w->ended);
    info=(struct q9a_session){0};
    assert(!q9a_driver_dispatch(0,Q9D_SESSION,(uintptr_t)&info,1) && !w->ended);
    text_cells = raster_cells = 0;
    assert(!q9a_driver_dispatch(0,Q9D_WINDOW_END,0,1) && w->ended && w->detached);
    assert(text_cells + raster_cells < cols * rows);
    memcpy(incremental, pixels, sizeof pixels);
    redraw();
    assert(!memcmp(incremental, pixels, sizeof pixels));
    puts("PASS eight one-pixel resize directions, maximize, taskbar, switcher, title and close");
}
static void pointer_test(void)
{
    SEND(0, "\033\160\000");
    SEND(0, "\033\053\314\001\206\000\004\000\002\000\002\252\377");
    assert(lookup(0xcc01) && !font_view(0xcc01).bytes);
    move_mouse(7, 8, 0);
    assert(mouse.connected && mouse.window == 4 && overlay.width == 4);
    assert(!resize_corner(3, cols*cw-1, rows*ch-1));
    graphics_mode(3, 1);
    assert(!canvas_mouse(3).inside); /* frame */
    move_mouse(120, 88, 0);
    move_mouse(120, 88, 0);
    struct q9a_canvas_mouse m = canvas_mouse(3);
    assert(m.inside && !canvas_mouse(0).inside);
    assert(m.x == 154 && m.y == 95);
    struct rect saved = windows[3].box;
    unsigned mx = mouse.x, my = mouse.y;
    windows[3].box.w = 40;
    windows[3].box.h = 20;
    mouse.x = (saved.x+20)*cw;
    mouse.y = (saved.y+10)*ch;
    struct q9a_canvas_mouse center = canvas_mouse(3);
    assert(center.inside && center.x == 160 && center.y == 100);
    mouse.y = (saved.y+inset())*ch;
    assert(!canvas_mouse(3).inside); /* top letterbox */
    windows[3].box = saved;
    mouse.x = mx;
    mouse.y = my;
    move_mouse(0,0,1);
    move_mouse(1,0,1);
    move_mouse(-1,0,0);
    assert(canvas_mouse(3).sequence == m.sequence+1);
    assert(canvas_mouse(3).press_x == m.x && canvas_mouse(3).press_y == m.y);
    move_mouse(-120,-88,0);
    move_mouse(-120,-88,0);
    graphics_mode(3, 0);
    unsigned initial = mouse.x;
    timed_move(16, 0, 0, 100);
    assert(mouse.x == initial + 16 && drawn_x == initial);
    for (unsigned t = 1; t <= 8; ++t) {
        poll_mouse(100 + t);
        assert(drawn_x == initial + 2 * t);
    }
    timed_move(-16, 0, 0, 110);
    poll_mouse(112);
    assert(drawn_x == initial + 12);
    timed_move(0, 0, 1, 113);
    assert(drawn_x == initial && mouse.x == initial && focus == 3);
    timed_move(0, 0, 0, 114);
    timed_move(-7, 0, 0, 115);
    timed_move(7, 0, 0, 119);
    poll_mouse(127);
    assert(drawn_x == initial);
    puts("PASS smooth motion, immediate button position, reversal and exact stop");
    move_mouse(0, 0, 1);
    assert(focus == 3);
    move_mouse(0, 0, 0);
    SEND(3, "\033\071\000\000");
    assert(!overlay.width);
    move_mouse(-16, 0, 0);
    assert(mouse.window == 3 && overlay.width == 4);
    SEND(2, "\033\071\314\002");
    assert(windows[2].pointer == 0xcc01);
    /* A title click raises a pane and preserves the exact pixel grab point. */
    SEND(1, "\033\040\000\074\030\020\010\007\000");
    move_mouse(0, 0, 1);
    assert(focus == 1 && drag == 1);
    struct rect before = window_pixels(&windows[1]);
    move_mouse(3, 5, 1);
    struct window *moving = &windows[1];
    assert(moving->pixel_remainder.x == 3 && moving->pixel_remainder.y == 5);
    assert(target_at(before.x + 2, before.y + 8) != 1);
    assert(target_at(before.x + before.w + 2, before.y + 8) == 1);

    graphics_mode(1, 1);
    memset(surfaces[1].back, 3, WM_WIDTH * WM_HEIGHT);
    dirty_all(&surfaces[1]);
    present(1);
    assert(pixels[before.y + before.h/2 + 5][before.x + before.w/2 + 3] == defaults[3]);
    unsigned mx_shifted = mouse.x, my_shifted = mouse.y;
    unsigned active_drag = drag;
    drag = WM_COUNT;
    mouse.x = before.x + before.w/2 + 3;
    mouse.y = before.y + before.h/2 + 5;
    struct q9a_canvas_mouse shifted = canvas_mouse(1);
    assert(shifted.inside && shifted.x == 160 && shifted.y == 100);
    mouse.x = mx_shifted;
    mouse.y = my_shifted;
    drag = active_drag;
    memcpy(incremental, pixels, sizeof pixels);
    redraw();
    assert(!memcmp(incremental, pixels, sizeof pixels));

    graphics_mode(1, 0);
    move_mouse(13, 11, 1);
    assert(moving->box.x == 62 && moving->box.y == 25 && !moving->pixel_remainder.x && !moving->pixel_remainder.y);
    memcpy(incremental, pixels, sizeof pixels);
    redraw();
    assert(!memcmp(incremental, pixels, sizeof pixels));
    move_mouse(0, 0, 0);
    assert(drag == WM_COUNT);
    resize_test();
    SEND(1, "\033\160\005");
    assert(overlay.width && mouse.window == 2);
    for (unsigned i=0; i<6; ++i) move_mouse(-127,-127,0);
    assert(!mouse.x && !mouse.y);
    SEND(1, "\033\063\001\014");
    assert(pixels[0][offset_x] == 0xffffff);
    move_mouse(20, 0, 0);
    assert(pixels[0][offset_x] == defaults[1]);
    static uint8_t surface[WM_WIDTH * WM_HEIGHT];
    static const uint32_t pal[256] = {0x123456};
    struct wm_raster r = {0,0,80,24,0,0,80,surface,pal,0,0,WM_WIDTH,WM_HEIGHT,{0},0,0,NULL,0,{0},WM_WIDTH,WM_HEIGHT};
    move_mouse(60,28,0);
    assert(!raster(&r) && pixels[28][offset_x + 80] == 0xffffff);
    move_mouse(20,0,0);
    assert(pixels[28][offset_x + 80] == 0x123456);
    for (unsigned i=0;i<10;i++) move_mouse(127,127,0);
    assert(mouse.x == 959 && mouse.y == 767);
    SEND(1, "\033\052\314\001");
    assert(!overlay.width);
    keyboard.input.motion[keyboard.input.motion_in]=0;
    keyboard.input.motion_in=(keyboard.input.motion_in+1)%32;
    poll_mouse(0);
    assert(!mouse.connected && !mouse.window);
    puts("PASS cursor selection, focus, title drag, clipping, text and graphics restoration");
}
#include "level2_test.h"
static void check_defaults(void)
{
    struct q9a_window_defaults primary = wm_overlapping(0);
    assert(primary.type == 2 && primary.width == 80 && primary.height == 24);
    struct q9a_window_defaults d = {0};
    struct q9a_window_defaults fourth = wm_grid_defaults(3, 80, 24);
    assert(fourth.x == 48 && fourth.width == 16 && fourth.height == 6);
    const unsigned colors[] = {0, 1, 5, 3};
    for (unsigned id = 1; id < WM_COUNT; ++id) {
        d = wm_overlapping(id);
        if (id < 4) {
            assert(d.bg == colors[id] && d.x == 16 * id && d.y == 5 * id);
            assert(d.width == 76 && d.height == 28);
        } else {
            assert(d.bg == id % 7 + 1 && d.width == 60 && d.height == 26);
            assert(d.x == 16 * (id % WM_ACROSS) && d.y == 4 * (id / WM_ACROSS));
        }
        for (unsigned cols = 16; cols <= WM_COLS; cols += 8)
            for (unsigned rows = 8; rows <= WM_ROWS; ++rows) {
                d = wm_grid_defaults(id, cols, rows);
                assert(d.width >= 4 && d.height >= 3);
                assert(d.x + d.width <= cols && d.y + d.height <= rows);
            }
        d = wm_grid_defaults(id, WM_COLS, WM_ROWS);
        assert(d.type == 255 && d.bg == 0 && d.pointer == 0xcc01);
        if (id < WM_BASE) {
            unsigned column = id % WM_ACROSS;
            assert(d.x == column * WM_COLS / WM_ACROSS);
            assert(d.x + d.width == (column + 1) * WM_COLS / WM_ACROSS);
            assert(d.y == id / WM_ACROSS * 12 && d.height == 12);
        } else {
            assert(d.x == (id - WM_BASE + 1) * 3 && d.x == d.y);
            assert(d.width == 64 && d.height == 24);
        }
    }
    assert(wm_display_op(Q9D_BLIT, 0, sizeof(struct wm_span)) == -1);
    assert(wm_display_op(Q9D_POINTER, (uintptr_t)&d, sizeof d) == -1);
    assert(wm_display_op(Q9D_RASTER, (uintptr_t)&d, 0) == -1);
}

static void tick(uint32_t ms)
{
    assert(!q9a_driver_dispatch(0, Q9D_POLL, 0, ms));
}
static void bluetooth_input_test(void)
{
    struct q9_hog_peer peer = {0};
    const uint8_t enter[8] = {0, 0, 40};
    const uint8_t motion[] = {0, 5, 3};
    assert(!q9_hog_open(&peer, &keyboard.input, 1, 20, 21));
    tick(1);
    unsigned x = mouse.x, y = mouse.y;
    assert(q9_hog_notify(&peer, 1, 20, enter, sizeof(enter), 1) == 1);
    assert(q9_hog_notify(&peer, 1, 21, motion, sizeof(motion), 1) == 1);
    tick(0);
    assert(q9a_driver_dispatch(0, Q9D_READ, 0, 0) == '\r');
    assert(mouse.x > x && mouse.y > y);
    q9_hog_close(&peer, 1);
    tick(3);
    assert(!mouse.connected);
    puts("PASS simulated Bluetooth keyboard and mouse reach the WinMan console");
}
static void blink_test(void)
{
    tick(100);
    SEND(0, "\014A\001\005\042\261");
    assert(shadow[0][0].cursor == 0xb2 && shadow[0][0].glyph == 'A');
    text_cells = raster_cells = 0;
    tick(599);
    assert(!text_cells);
    tick(600);
    assert(text_cells == 1 && !shadow[0][0].cursor && shadow[0][0].glyph == 'A');
    tick(650);
    assert(text_cells == 1);
    keypress(0, 4);
    tick(700);
    assert(text_cells == 2 && shadow[0][0].cursor == 0xb2);
    assert(q9a_driver_dispatch(0, Q9D_READ, 0, 0) == 'a');
    tick(1199);
    assert(text_cells == 2);
    tick(1200);
    assert(text_cells == 3 && !shadow[0][0].cursor);
    SEND(0, "\005\040");
    text_cells = 0;
    tick(1700);
    assert(!text_cells && !shadow[0][0].cursor);
    SEND(0, "\005\041");
    assert(shadow[0][0].cursor == 0xb2);
    SEND(0, "\005\040\037\044B\037\045C");
    text_cells = 0;
    tick(2000);
    assert(shadow[0][0].glyph == 'B');
    tick(2500);
    assert(shadow[0][0].glyph == ' ' && shadow[0][1].glyph == 'C');
    tick(3000);
    assert(shadow[0][0].glyph == 'B' && text_cells == 2 && !raster_cells);
    SEND(0, "\014\005\041");
    keypress(0, 5);
    tick(UINT32_MAX - 249);
    assert(q9a_driver_dispatch(0, Q9D_READ, 0, 0) == 'b');
    tick(249);
    assert(shadow[0][0].cursor);
    tick(250);
    assert(!shadow[0][0].cursor);
    tick(750);
    assert(shadow[0][0].cursor);
    SEND(0, "\005\043");
    SEND(0, "\031"); /* 25 x 10 ms, split across writes */
    assert(windows[0].cursor_ms == 250 && windows[1].cursor_ms == 500);
    tick(999);
    assert(shadow[0][0].cursor);
    tick(1000);
    assert(!shadow[0][0].cursor);
    SEND(0, "\005\043\000");
    assert(shadow[0][0].cursor);
    text_cells = 0;
    tick(1500);
    tick(2000);
    assert(shadow[0][0].cursor && !text_cells);
    SEND(0, "\005\040\005\043\031");
    tick(2250);
    assert(!shadow[0][0].cursor);
    SEND(0, "\005\041");
    assert(shadow[0][0].cursor == 0xb2);
    tick(2500);
    assert(!shadow[0][0].cursor);
    SEND(0, "\005\043\062");
    windows[0].cursor = 0;
    SEND(0, "\014");
    puts("PASS 500 ms cursor, key reset, custom glyph, hide/show, wrap and sparse text blink");
}
/* Compare clipped fragments with the direct nearest-neighbor definition.
 * Exercise fractional upscaling, shrinking and both letterbox axes. */
static void check_scaled_spans(void)
{
    static uint8_t source[WM_WIDTH * WM_HEIGHT];
    static uint32_t colors[256];
    for (unsigned i=0; i<256; ++i) colors[i]=0x123400+i;
    for (unsigned i=0; i<sizeof source; ++i) source[i]=(uint8_t)(i*7+i/WM_WIDTH);
    grid(0);
    for (unsigned width=5; width<=125; width+=15) {
        unsigned height=width%17+11, bw=width*cell_width, bh=height*cell_height;
        unsigned vw, vh;
        wm_fit_canvas(bw,bh,&vw,&vh);
        unsigned ox=(bw-vw)/2, oy=(bh-vh)/2;
        for (unsigned row=0; row<height; ++row) {
            for (unsigned left=0; left<width; left+=7) {
                unsigned count=width-left<7 ? width-left : 7;
                struct wm_raster part = {0,0,width,height,left,row,count,source,colors,
                                         0,0,WM_WIDTH,WM_HEIGHT,{0},0,0,NULL,0,{0},WM_WIDTH,WM_HEIGHT};
                assert(!raster_cells_span(&part));
            }
        }
        for (unsigned y=0; y<bh; ++y)
            for (unsigned x=0; x<bw; ++x) {
                uint32_t expected=0;
                if (x-ox<vw && y-oy<vh)
                    expected=colors[source[((y-oy)*WM_HEIGHT/vh)*WM_WIDTH+(x-ox)*WM_WIDTH/vw]];
                assert(pixels[y][x]==expected);
            }
    }
    grid(80);
    redraw();
    puts("PASS clipped raster spans match nearest-neighbor reference");
}

static void check_expanded_grid(void)
{
    struct q9a_window_defaults d = {0};
    assert(!q9a_driver_dispatch(0,Q9D_WINDOW_DEFAULTS,(uintptr_t)&d,WM_COUNT-1));
    action(WM_MOSAIC);
    for (unsigned row=0; row<4; ++row) {
        unsigned x=0;
        for (unsigned col=0; col<6; ++col) {
            struct rect b=windows[row*6+col].box;
            assert(b.x==x && b.w>=4);
            x+=b.w;
        }
        assert(x==cols);
    }
    struct wm_status status;
    assert(!q9a_driver_dispatch(0,Q9D_STATUS,(uintptr_t)&status,sizeof status));
    assert(status.focus==focus && status.columns==width(&windows[focus]));
    assert(q9a_driver_dispatch(0,Q9D_STATUS,(uintptr_t)&status,sizeof status-1)<0);
    puts("PASS 24 windows across six contiguous columns and focus query");
}

#include "ansi_test.h"
static void widescreen_test(void)
{
    static uint32_t wide[1080][1928];
    q9_fb_init(&screen, &wide[0][0], 1920, 1080, 1928, 1080, NULL, NULL);
    grid_cols = grid_rows = 0;
    assert(grid(0) == (128 | (48 << 16)));
    assert(cell_width == 15 && cell_height == 22 && offset_x == 0 && offset_y == 12);
    const uint32_t colors[16] = {0x123456};
    struct wm_span edge = {127, 47, 1, blank, colors, {0}, colors, 0, {0}};
    assert(!blit(&edge));
    assert(wide[1067][1919] == colors[0] && wide[1068][1919] == 0);
    assert(grid(80) == (80 | (24 << 16)));
    assert(cell_width == 24 && cell_height == 45 && !offset_x && !offset_y);
    assert(grid(40) == (40 | (24 << 16)));
    assert(cell_width == 48 && cell_height == 45 && !offset_x && !offset_y);
    assert(display_cell_pixels());
    assert(font_view(0).version == lookup(0xc805)->version);
    check_native_font(80, 24, 45);
    extended_ink();
    assert(font_view(0).version == lookup(0xc805)->version);
    check_native_font(0, 15, 22);
    extended_ink();
    assert(font_view(0).version == lookup(0xc804)->version);
    puts("PASS 1080p grid and native-resolution console glyphs");
}

static void uhd_text_test(void)
{
    static uint32_t uhd[2160][3848];
    q9_fb_init(&screen,&uhd[0][0],3840,2160,3848,2160,NULL,NULL);
    grid_cols = grid_rows = 0;
    assert(grid(80) == (80 | (24 << 16)));
    assert(cell_width == 48 && cell_height == 90);
    const uint8_t glyph = 3;
    const uint32_t fg[16] = {0xffffff}, bg[16] = {0};
    struct wm_cell cell = {0};
    struct wm_span span = {0, 0, 1, &cell, fg, {&glyph, 2, 1, 0x85, 1, 1}, bg, 0, {0}};
    assert(!blit(&span));
    assert(uhd[45][0] == 0xffffff && uhd[45][47] == 0);
    assert(uhd[45][23] > uhd[45][24] && uhd[45][23] < 0xffffff && uhd[45][24] > 0);
    assert(uhd[45][48] == 0);
    assert(grid(0) == (128 | (48 << 16)));
    assert(display_cell_pixels());
    assert(font_view(0).version == lookup(0xc806)->version);
    check_native_font(0, 30, 45);
    extended_ink();
    puts("PASS 4K smoothing and native 30 × 45 shell and title glyphs");
}

static void wide_canvas_test(void)
{
    static char frame[WM_WIDE_WIDTH * WM_WIDE_HEIGHT];
    const char block[] = {27, 0x79, 0, 0, 0, 2, (char)128, (char)240};
    size_t allocated = gp_live;
    gp_fail = 1;
    SEND(0, "\033\161\003");
    assert(!q9a_driver_dispatch(0, Q9D_CANVAS_SIZE, 0, 0));
    gp_fail = 0;
    SEND(0, "\033\161\003");
    assert(q9a_driver_dispatch(0, Q9D_CANVAS_SIZE, 0, 0) == (640 | (240 << 16)));
    for (unsigned y = 0; y < WM_WIDE_HEIGHT; ++y)
        for (unsigned x = 0; x < WM_WIDE_WIDTH; ++x)
            frame[y * WM_WIDE_WIDTH + x] = 1 + (x & 1) + 2 * (y & 1);
    send(0, block, sizeof block);
    for (unsigned i = 0; i < sizeof frame; i += WM_WIDE_WIDTH)
        send(0, frame + i, WM_WIDE_WIDTH);
    SEND(0, "\033\172");
    assert(!memcmp(surfaces[0].front, frame, sizeof frame));
    struct rect box = canvas_pixels(&windows[0]);
    unsigned vw, vh;
    wm_fit_canvas(box.w, box.h, &vw, &vh);
    unsigned ox = offset_x + box.x + (box.w - vw) / 2;
    unsigned oy = offset_y + box.y + (box.h - vh) / 2;
    assert(vw >= WM_WIDE_WIDTH && vh >= WM_WIDE_HEIGHT);
    for (unsigned y = 0; y < vh; ++y)
        for (unsigned x = 0; x < vw; ++x) {
            unsigned px = x * WM_WIDE_WIDTH / vw, py = y * WM_WIDE_HEIGHT / vh;
            unsigned color = (uint8_t)frame[py * WM_WIDE_WIDTH + px];
            assert(pixels[oy + y][ox + x] == pixel_color(surfaces[0].palette[color]));
        }
    SEND(0, "\033\161\000");
    assert(gp_live == allocated);
    puts("PASS wide canvas retains one-pixel strokes in every column and row");
}

int main(int argc, char **argv)
{
    check_defaults();
    memset(pixels, 0x5a, sizeof pixels);
    q9_fb_init(&screen, &pixels[0][0], 1024, 768, 1032, 768, 0, 0);
    struct q9a_console_devices dev = {.allocate = gp_alloc, .release = gp_free, .input = {0, input}, .output = {0, display}};
    keyboard.input.window_keys = 1;
    assert(!q9a_driver_dispatch(0, Q9D_START, (uintptr_t)&dev, sizeof dev));
    check_size(80, 24);
    wide_canvas_test();
    bluetooth_input_test();
    check_scaled_spans();
    blink_test();
    assert(argc > 4);
    for (unsigned i = 0; i < 5; ++i) {
        unsigned family = i % 4;
        unsigned id = i == 4 ? 1 : i; /* Reload the default through a JetBrains window. */
        unsigned previous_font = windows[id].font;
        FILE *file = fopen(argv[family + 1], "rb");
        assert(file);
        char block[137];
        size_t n;
        while ((n = fread(block, 1, sizeof block, file)))
            send(id, block, n);
        assert(feof(file) && !transfers[id].remaining);
        fclose(file);
        assert(windows[id].font == previous_font);
        if (i && i < 4) {
            const char select[] = {27, 0x3a, (char)(200 + i), 0};
            send(id, select, sizeof select);
            assert(windows[id].font == (200 + i) << 8);
        }
    }
    assert(gp_used == 4 * FONT_BYTES + UHD_BYTES);
    screen_mode(40);
    for (unsigned id = 0; id < 4; ++id)
        assert(font_view(windows[id].font).version == lookup(((200 + id) << 8) + 3)->version);
    arrange(GRID);
    for (unsigned id = 0; id < 4; ++id) {
        struct rect box = windows[id].box;
        assert(shadow[box.y + 1][box.x + 1].version == lookup(((200 + id) << 8) + 1)->version);
        if (id) {
            SEND(id, "\033\072\000\000");
            kill_buffer((200 + id) << 8);
        }
    }
    assert(gp_used == FONT_BYTES + UHD_BYTES);
    screen_mode(80);
    for (unsigned id = 1; id < WM_COUNT; ++id)
        windows[id].hidden = 1; /* Restore the single-shell startup layout. */
    argv += 4; argc -= 4;
    assert(shadow[0][0].version == lookup(0xc802)->version);
    check_native_font(80, 12, 32);
    check_native_font(40, 24, 32);
    check_native_font(0, 8, 16);
    grid(80);
    redraw();
    SEND(0, "\014\177\200\261\377");
    assert(shadow[0][0].glyph==127 && shadow[0][1].glyph==128 &&
           shadow[0][2].glyph==177 && shadow[0][3].glyph==255);
    SEND(0, "\014");
    /* Reserved Level 2 buffer, split header, literal payload, per-window selection. */
    SEND(1, "\033\051\011\001\004\000");
    assert(lookup(0x901) && !font_view(0x901).bytes);
    SEND(1, "\033\053\011");
    SEND(1, "\001\005\000\010\000\010\004\000");
    char legacy[1024] = {27, 13, 0, 10, 27, 42};
    legacy['A' * 8] = (char)128;
    send(1, legacy, 1023);
    assert(!lookup(0x901) && windows[1].col == 0);
    send(1, legacy + 1023, 1);
    SEND(1, "\033\072\011\001");
    assert(windows[1].font == 0x901 && !windows[0].font);
    SEND(0, "\033\072\011\001\014A");
    assert(pixels[0][offset_x] == 0xffffff && pixels[0][offset_x + 11] == 0);
    SEND(1, "\033\053\011\001\005\000\010\000\010\004\000");
    legacy['A' * 8] = 1;
    send(1, legacy, 1023);
    assert(pixels[0][offset_x] == 0xffffff);
    send(1, legacy + 1023, 1);
    assert(!pixels[0][offset_x] && pixels[0][offset_x + 11] == 0xffffff);
    SEND(0, "\033\052\011\000");
    assert(!lookup(0x901) && gp_used == FONT_BYTES + UHD_BYTES);
    SEND(0, "\033\072\000\000\014");
    SEND(1, "\033\072\000\000");
    SEND(1, "\033\053\011\001\005\000\010\000\010\000\003\033\015\000");
    assert(!lookup(0x901) && windows[1].col == 0 && !transfers[1].remaining);
    puts("PASS native console fonts, split GPLoad, shared replacement, selection and group release");
    char sample[40*64];
    for (unsigned i=0;i<sizeof sample;i++)
        sample[i]='A'+i%26;
    compare_writes(sample, 79, 1);
    compare_writes(sample, 80, 1); /* The cursor waits on the full line. */
    SEND(0, "\005\045\000");
    compare_writes(sample, 80, 2);
    SEND(0, "\005\045\001");
    ansi_test();
    for (unsigned i=0;i<sizeof sample;i+=64) {
        sample[i+62]=13;
        sample[i+63]=10;
    }
    compare_writes(sample, sizeof sample, 24);
    assert(layout == FULL && focus == 0 && cell_width == 12 && cell_height == 32);
    hot(43);
    assert(focus == 0);
    hot(10);
    check_size(62, 22);
    check_frame(defaults[11]);
    screen.rgb_bytes = 1;
    redraw();
    check_frame(0xffff50);
    screen.rgb_bytes = 0;
    redraw();
    check_frame(defaults[11]);
    struct wm_font_view frame_font = font_view(0);
    unsigned fw = frame_font.bytes ? frame_font.width : 8;
    unsigned fh = frame_font.bytes ? frame_font.height : 8;
    for (unsigned y = 0; y < cell_height; ++y) {
        unsigned glyph_y = ((y + 1) * fh - 1) / cell_height;
        uint64_t name[] = {glyph_row('/', glyph_y, fw, &frame_font),
                           glyph_row('w', glyph_y, fw, &frame_font), glyph_row('1', glyph_y, fw, &frame_font)};
        for (unsigned x = 0; x < cell_width; ++x) {
            unsigned glyph_x = ((x + 1) * fw - 1) / cell_width;
            for (unsigned i = 0; i < 3; ++i)
                assert((pixels[offset_y + y][offset_x + (2 + i) * cell_width + x] == 0xf0f5fa) ==
                       (((name[i] >> (2 * glyph_x)) & 3) == 3));
        }
    }
    const struct { unsigned mod, code, expected; } cycle[] = {
        {2, 0x9c, 3}, {0, 0x9c, 0}, {0, 0x9c, 1}, {32, 0x9c, 0},
        {2, 0xd8, 3}, {0, 0xd8, 0}, {0, 0xd8, 1}, {32, 0xd8, 0},
        {1, 80, 3}, {16, 79, 0}, {1, 79, 1}, {16, 80, 0}, /* Ctrl-arrows */
        {0, 0x4a, 0}, {2, 0x4a, 0}, /* Home and Shift-Home */
        {4, 80, 0}, {4, 79, 1}, {4, 79, 1}, {4, 80, 0} /* Alt stays in row */
    };
    for (unsigned i = 0; i < sizeof cycle / sizeof cycle[0]; ++i) {
        keypress(cycle[i].mod, cycle[i].code);
        q9a_driver_dispatch(0, Q9D_POLL, 0, 0);
        assert(focus == cycle[i].expected);
        check_frame(defaults[focus == 0 ? 11 : 8]);
        /* Home reaches the active path as CSI H. The shifted test also repeats. */
        if (cycle[i].code == 0x4a) {
            const char *sequence = cycle[i].mod ? "\033[H\033[H" : "\033[H";
            while (*sequence)
                assert(q9a_driver_dispatch(0, Q9D_READ, 0, focus) == *sequence++);
        }
        for (unsigned n = 0; n < 4; ++n)
            assert(q9a_driver_dispatch(0, Q9D_READ, 0, n) == -1);
    }
    SEND(0, "A\033\x32");
    SEND(1, "B");
    SEND(0, "\002C");
    assert(shadow[1][1].glyph == 'A' && shadow[1][2].fg == defaults[2]);
    assert(shadow[1][65].glyph == 'B' && shadow[1][65].fg == defaults[15]);
    SEND(0, "\033\x31\002\044");
    assert(shadow[1][2].fg == 0xff0000);
    SEND(0, "\033\x33\001\014");
    assert(shadow[2][2].bg == defaults[1]);
    SEND(0, "\002!!\037\040\037\042X");
    assert(shadow[2][2].glyph == 'X' && shadow[2][2].fg == defaults[1]);
    assert(shadow[2][2].style & WM_UNDERLINE);
    keypress(0, 4);
    keypress(4, 59);
    keypress(0, 5);
    q9a_driver_dispatch(0, Q9D_POLL, 0, 0);
    assert(focus == 1 && q9a_driver_dispatch(0, Q9D_READ, 0, 1) == 'b');
    assert(q9a_driver_dispatch(0, Q9D_READ, 0, 0) == 'a');
    assert(q9a_driver_dispatch(0, Q9D_READ, 0, 1) == -1);
    hot(43);
    assert(focus == 2);
    hot(40);
    check_size(128, 48);
    SEND(1, "hidden");
    assert(shadow[0][0].glyph == ' ');
    hot(40);
    check_size(62, 22);
    assert(shadow[1][66].glyph == 'h');
    hot(11);
    check_size(126, 22);
    hot(25);
    check_size(62, 46);
    hot(7);
    check_size(126, 22);
    hot(37);
    check_size(80, 24);
    assert(cell_width == 12 && cell_height == 32);
    hot(33);
    check_size(40, 24);
    assert(cell_width == 24 && offset_x == 32);
    SEND(2, "\014\002G7Z");
    assert(shadow[23][39].glyph == 'Z'); /* The last cell does not scroll. */
    hot(10);
    check_size(62, 22);
    SEND(1, "\033\040\002\000\000\120\030\007\000\001");
    check_size(80, 24);
    SEND(1, "\033\160\006");
    check_size(40, 24);
    SEND(1, "\033\160\000");
    check_size(62, 22);
    SEND(0, "\014top");
    SEND(1, "\033\040\000\000\000\020\010\007\000over");
    assert(shadow[1][1].glyph == 'o');
    SEND(1, "\033\044");
    assert(shadow[1][1].glyph == 't');
    hot(10);
    hot(58);
    for (unsigned i = 0; i < 128; i++)
        SEND(0, "test\r\n");
    assert(shadow[21][1].glyph == 't' && shadow[22][1].glyph == ' ');
    assert(shadow[1][65].glyph != 'o');
    SEND(1, "new");
    assert(shadow[1][65].glyph == 'n');
    graphics_test();
    if (argc>1) procedure(argv[argc-1]); /* wreset, including both graphics modes */
    for (unsigned i=0;i<4;++i) assert(!surfaces[i].mode);
    for (int i = 1; i < argc; i++)
        procedure(argv[i]);
    level2_test();
    SEND(0, "\033\140\000\340\240\040\377\033\141\001\121\043\020\377");
    assert(windows[0].palette[0] == 0xe0a020 && windows[0].background[1] == 0x512310);
    assert(windows[0].background[0] != 0xe0a020 && windows[1].palette[0] != 0xe0a020);
    SEND(0, "\033\060");
    assert(windows[0].background[1] == defaults[1]);
    SEND(0, "\005\042\261");
    assert(windows[0].cursor == 0xb2 && !windows[1].cursor);
    SEND(0, "\005\040");
    assert(!windows[0].visible && windows[0].cursor == 0xb2);
    SEND(0, "\005\041");
    assert(windows[0].visible && windows[0].cursor == 0xb2);
    pointer_test();
    pointer_overlap_test();
    desktop_test();
    gp_test();
    check_expanded_grid();
    for (unsigned y = 0; y < 768; y++)
        for (unsigned x = 1024; x < 1032; x++)
            assert(pixels[y][x] == 0x5a5a5a5a);
    widescreen_test();
    uhd_text_test();
    assert(!q9a_driver_dispatch(0, Q9D_STOP, 0, 0) && !gp_live && !gp_used);
    puts("PASS Pi windows: geometry, keyboard routing, palette, controls, overlap, scroll and pitch");
}
