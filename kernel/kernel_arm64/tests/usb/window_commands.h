/* Run display and window command parsers with host substitutes for I/O.
 * The input subset here is the simple redirected commands in the demo files. */
#define Q9A_USER_H
#include "abi.h"
struct result {
    int64_t value;
};
static unsigned target;
static void put(const char *s) { send(target, s, strlen(s)); }
static void number(unsigned n)
{
    char buf[16];
    snprintf(buf, sizeof buf, "%u", n);
    put(buf);
}
static struct result call(unsigned op, uintptr_t a, uintptr_t b)
{
    if (op == Q9A_I_OPEN) {
        const char *name = (void *)a;
        unsigned unit;
        assert(sscanf(name, "/w%u", &unit)==1 && unit && unit <= WM_COUNT);
        return (struct result){2 + unit};
    }
    assert(op == Q9A_I_GETSTT && b == Q9A_SS_WSIZE && a >= 3 && a <= 2 + WM_COUNT);
    return (struct result){q9a_driver_dispatch(0, Q9D_GRID, 0, a - 3)};
}
static struct result call3(unsigned op, unsigned path, uintptr_t data, unsigned length)
{
    assert(op == Q9A_I_WRITE && (path == 1 || (path >= 3 && path <= 2 + WM_COUNT)));
    send(path == 1 ? target : path - 3, (void *)data, length);
    return (struct result){length};
}
static struct result call4(unsigned op, unsigned path, unsigned code, uintptr_t data, unsigned length)
{
    assert(op == Q9A_I_GETSTT && path >= 3 && path <= 2 + WM_COUNT && code == Q9A_SS_MOUSE);
    return (struct result){q9a_driver_dispatch(0, Q9D_MOUSE, data, length)};
}
#define q9a_program window_command
#include "../../../../cmds/common/programs/window.c"
#undef q9a_program
#define q9a_program display_command
#include "../../../../cmds/common/programs/display.c"
#undef q9a_program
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
        char *redir = strstr(line, " <>/w");
        target = 0;
        if (redir) {
            /* The packaged IOMan test covers concurrent wildcard opens. */
            assert(!redir[5] || (redir[5] >= '1' && redir[5] <= '4' && !redir[6]));
            target = redir[5] ? redir[5] - '1' : 1;
            *redir = 0;
        }
        if (!strncmp(line, "iniz -k ", 8)) continue; /* covered by bindings_test */
        if (!strncmp(line, "window ", 7))
            assert(!window_command(line + 7));
        else if (!strncmp(line, "display ", 8))
            assert(!display_command(line + 8));
        else if (!strncmp(line, "echo ", 5)) {
            put(line + 5);
            put("\r\n");
        } else
            assert(!strcmp(line, "mfree") || !strcmp(line, "procs"));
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
