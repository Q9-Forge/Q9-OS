static int64_t wm_query(unsigned op, uintptr_t a, uintptr_t b)
{
    return q9a_driver_dispatch(0, op, a, b);
}
static void wm_command_write(unsigned id, const char *bytes, unsigned length, int standard)
{
    (void)standard;
    send(id, bytes, length);
}
#include "../monitor.h"

static void procedure(const char *name)
{
    FILE *file = fopen(name, "rb");
    assert(file);
    char line[256];
    unsigned n = 0;
    for (int ch; (ch = fgetc(file)) != EOF;) {
        if (ch != '\r' && ch != '\n') {
            assert(n + 1 < sizeof line);
            line[n++] = ch;
            continue;
        }
        line[n] = 0;
        n = 0;
        /* Wildcard lifetime is checked by the IOMan tests. */
        size_t length = strlen(line);
        if (length >= 5 && !strcmp(line + length - 5, " <>/w")) {
            assert(length + 1 < sizeof line);
            strcat(line, "2");
        }
        if (!strncmp(line, "iniz -k ", 8)) continue; /* covered by bindings_test */
        int result = wm_demo_line(line, 0);
        if (result < 0) assert(!strcmp(line, "mfree <>/w3") || !strcmp(line, "procs <>/w2"));
        else assert(!result);
    }
    assert(!n);
    fclose(file);
    for (unsigned i = 0; i < 4; i++)
        assert(!windows[i].prefix);
    const char *base = strrchr(name, '/') + 1;
    if (!strcmp(base, "wlayer")) {
        assert(windows[0].depth == 1 && surfaces[0].front[96*WM_WIDTH+160] == 5);
        SEND(0, "\033\043");
        assert(!windows[0].depth && surfaces[0].front[96*WM_WIDTH+160] == 11);
    }
    if (!strcmp(base, "wplot")) {
        assert(windows[0].screen == 8 && surfaces[0].front[8*WM_WIDTH+8] == 11);
        assert(surfaces[0].front[112*WM_WIDTH+160] == (14 ^ 15));
    }
    if (!strcmp(base, "wprotect"))
        assert(windows[1].box.x == 64 && windows[1].box.y == 0 && !windows[0].protect);
    if (!strcmp(base, "wcheck")) {
        assert(windows[0].text[1][0].style & WM_BOLD);
        assert(windows[0].text[2][0].style & WM_UNDERLINE);
        assert(windows[1].text[4][4].glyph == ' ' && !windows[1].depth);
        for (unsigned i = 0; i < 3; i++)
            assert(windows[2].text[1+2*i][8*i].glyph == 'C');
        assert(surfaces[3].front[100*WM_WIDTH+160] == 14 && !lookup(0x4501));
    }
    if (!strcmp(base, "wdefault")) {
        for (unsigned i = 1; i < 4; i++) {
            assert(windows[i].box.x == (i&1 ? 64 : 0) && windows[i].box.y == (i&2 ? 24 : 0));
            assert(windows[i].text[0][0].glyph == 'R' && !windows[i].bg && !surfaces[i].mode);
        }
    }
    if (!strcmp(base, "wover")) {
        assert(!windows[0].depth && windows[0].text[6][6].glyph == 'W');
        assert(windows[0].text[6][5].attr == 0x1f && windows[0].text[6][6].attr == 0x5f);
    }
    if (!strcmp(base, "wdraw")) {
        for (unsigned i = 0; i < 3; i++)
            assert(surfaces[3].front[(32+i*32)*WM_WIDTH+32+i*96] == 15);
        assert(!lookup(0x4502));
    }
    if (!strcmp(base, "wwild"))
        assert(windows[1].text[0][0].glyph == 'F' && windows[1].text[1][0].glyph == 'R');
    if (!strcmp(base, "w40"))
        check_size(40, 24);
    if (!strcmp(base, "w80") || !strcmp(base, "wcolors"))
        check_size(80, 24);
    if (!strcmp(base, "w128"))
        check_size(128, 48);
    if (!strcmp(base, "wstack")) {
        assert(layout == CUSTOM && focus == 2);
        /* /w3 and /w4 don't overlap. Only their borders and cursors change. */
        check_focus(3, 0);
        check_focus(0, 0);
        check_focus(1, 0);
        check_focus(2, 0);
        /* A raised picture needs pixels only where it was obscured. */
        SEND(0, "\033\161\001\033\163\003\033\172");
        check_focus(0, 55 * 23); /* Interior covered by /w2 and /w3. */
        check_focus(3, 0);
        SEND(0, "\033\161\000");
    }
    if (!strcmp(base, "wgrid")) {
        const uint32_t bg[] = {0x000055, 0x005500, 0x550000, 0x550055};
        assert(layout == GRID && windows[3].fg == 13);
        for (unsigned i = 0; i < 4; ++i) {
            unsigned x = windows[i].box.x + 1, y = windows[i].box.y + 1;
            assert(shadow[y][x].bg == bg[i]);
            assert(pixels[(y + 3) * 16][x * 8] == bg[i]);
            SEND(i, "\014");
            for (unsigned r = 0; r < 24; ++r)
                SEND(i, "row\r\n");
            assert(shadow[y][x].bg == bg[i] && shadow[y + 21][x].bg == bg[i]);
        }
    }
    if (!strcmp(base, "wdev"))
        assert(layout == DEVELOPMENT);
    if (!strcmp(base, "whoriz"))
        check_size(126, 22);
    if (!strcmp(base, "wvert"))
        check_size(62, 46);
    if (!strcmp(base, "wreset"))
        for (unsigned i = 0; i < 4; i++)
            assert(windows[i].fg == 15 && !windows[i].bg && !windows[i].style && !windows[i].col &&
                   !windows[i].row);
    printf("PASS %s\n", base);
}
