/* Mixed-window demo. All graphics go through the same raw SCF path as display. */
#include <programs/user.h>

static int output(unsigned path, const void *bytes, unsigned size)
{
    return call3(Q9A_I_WRITE, path, (uintptr_t)bytes, size).value != size;
}
#define WRITE_LITERAL(path, str) output(path, str, sizeof(str) - 1)

static int label(unsigned path, unsigned x, unsigned y, const char *text, unsigned color)
{
    while (*text) {
        uint8_t glyph[] = {27, 0x7b, x >> 8, x, y, *text++, color};
        if (output(path, glyph, sizeof glyph))
            return 1;
        x += 8;
    }
    return 0;
}
static int set_rgb(unsigned path, unsigned i, uint32_t rgb)
{
    uint8_t code[] = {27, 0x72, i, rgb >> 16, rgb >> 8, rgb};
    return output(path, code, sizeof code);
}
static void scanline(uint8_t *line, unsigned y)
{
    line[0] = 27;
    line[1] = 0x79;
    line[2] = line[3] = 0;
    line[4] = y;
    line[5] = 1;
    line[6] = 64;
    line[7] = 1;
}
static int ridge(int x, int center, int rise)
{
    int d = x - center;
    return rise - (d < 0 ? -d : d) * 2 / 3;
}
static int coast(unsigned path)
{
    static const uint32_t colors[] = {0x121330, 0x27215a, 0x56327d, 0x99478b, 0xdc5b80, 0xf98271,
                                      0xffad73, 0xffdf91, 0xffffcb, 0x252752, 0x121932, 0x3c3871,
                                      0x48438c, 0x7160a0, 0xaf669e, 0xffefdb};
    if (WRITE_LITERAL(path, "\033\161\001"))
        return 1;
    for (unsigned i = 0; i < 16; ++i)
        if (set_rgb(path, i, colors[i]))
            return 1;
    unsigned rng = 793;
    for (int y = 0; y < 200; y++) {
        uint8_t line[328];
        scanline(line, y);
        for (int x = 0; x < 320; x++) {
            rng = rng * 1664525 + 1013904223;
            int dx = x - 206, dy = y - 86, level = y / 17;
            int c = level + 1;
            if (y < 46 && (rng >> 24) == 0)
                c = 15;
            if (dx * dx * 25 + dy * dy * 36 < 44 * 44 * 25 && (y < 79 || y % 6 > 1))
                c = y < 73 ? 8 : 7;
            int h = 111 - y;
            if (h >= 0) {
                if (h < ridge(x, 32, 57) || h < ridge(x, 83, 41) || h < ridge(x, 283, 34))
                    c = 11;
                if (h < ridge(x, 4, 46) || h < ridge(x, 53, 32) || h < ridge(x, 131, 15) ||
                    h < ridge(x, 312, 45))
                    c = 9;
            } else {
                int wave = ((y * 17 + x / 7 + (rng >> 30)) % 13);
                c = y < 140 ? 13 : y < 161 ? 12 : 11;
                if (wave < 3)
                    c = y < 150 ? 14 : 9;
                if (dx * dx < (-h + 9) * 18 && wave > 5)
                    c = y < 129 ? 7 : y < 164 ? 6 : 5;
            }
            if (y > 133 + x / 4 || y > 180 - (x - 237) / 2)
                c = 10;
            line[8 + x] = c;
        }
        if (output(path, line, sizeof line))
            return 1;
    }
    /* Lighthouse, lantern and beam, assembled from drawing commands. */
    static const uint8_t tower[] = {
        27, 0x75, 0,  72, 83,   0,  156, 78,   7,  27, 0x75, 0,  72, 84,   0,  143, 86,   7,  27, 0x77, 0,
        60, 88,   0,  74, 154,  10, 27,  0x77, 0,  57, 131,  0,  77, 155,  10, 27,  0x77, 0,  56, 87,   0,
        78, 90,   10, 27, 0x77, 0,  60,  78,   0,  74, 87,   10, 27, 0x77, 0,  62,  80,   0,  72, 85,   8,
        27, 0x77, 0,  67, 80,   0,  68,  85,   10, 27, 0x75, 0,  57, 78,   0,  67,  71,   10, 27, 0x75, 0,
        67, 71,   0,  77, 78,   10, 27,  0x77, 0,  62, 75,   0,  72, 79,   10, 27,  0x75, 0,  67, 71,   0,
        67, 65,   10, 27, 0x77, 0,  71,  91,   0,  73, 130,  6,  27, 0x77, 0,  63,  106,  0,  65, 111,  7};
    return output(path, tower, sizeof tower) || label(path, 10, 182, "G1  /  16 COLORS", 15) ||
           WRITE_LITERAL(path, "\033\172");
}
/* Fixed-point Mandelbrot set, with a continuous cyclic palette. */
static int fractal(unsigned path)
{
    static const uint32_t stops[] = {0x0b1129, 0x184978, 0x18bdd0, 0xf5ecaa, 0xf68a54,
                                     0xcd426a, 0x683790, 0x383381, 0x0b1129};
    if (WRITE_LITERAL(path, "\033\161\002"))
        return 1;
    for (unsigned i = 0; i < 256; i++) {
        unsigned rgb = 0;
        for (unsigned shift = 0; shift < 24; shift += 8) {
            unsigned a = (stops[i / 32] >> shift) & 255, b = (stops[i / 32 + 1] >> shift) & 255;
            rgb |= ((a * (32 - i % 32) + b * (i % 32)) / 32) << shift;
        }
        if (set_rgb(path, i, rgb))
            return 1;
    }
    for (int y = 0; y < 200; y++) {
        uint8_t line[328];
        scanline(line, y);
        for (int x = 0; x < 320; x++) {
            int a = (x - 221) * 43, b = (y - 100) * 52, r = 0, i = 0, n = 0;
            while (n < 96 && r * r + i * i < 4 * 4096 * 4096) {
                int next = (r * r - i * i) / 4096 + a;
                i = 2 * r * i / 4096 + b;
                r = next;
                ++n;
            }
            line[8 + x] = n == 96 ? 0 : n * 7;
        }
        if (output(path, line, sizeof line))
            return 1;
    }
    return label(path, 10, 182, "G2  /  256 COLORS", 96) || WRITE_LITERAL(path, "\033\172");
}
int q9a_program(const char *args)
{
    (void)args;
    unsigned paths[4];
    for (unsigned i = 0; i < 4; i++) {
        char name[] = {'/', 'w', '1' + i, 0};
        int64_t fd = call(Q9A_I_OPEN, (uintptr_t)name, 2).value;
        if (fd < 0)
            return 1;
        paths[i] = fd;
    }
    if (WRITE_LITERAL(
            paths[0],
            "\033\161\000\037\041\037\043\037\045\005\041\033\160\000\033\060\033\062\013\033\063\000\014"
            "\r\n  Q9  /  GRAPHICS WINDOWS\r\n\r\n\033\062\017"
            "  /w2    Sunset coast     320 x 200    G1\r\n"
            "  /w3    Mandelbrot       320 x 200    G2\r\n\r\n") ||
        WRITE_LITERAL(paths[3], "\033\161\000\037\041\037\043\037\045\005\041\033\060\033\061\006\001\033"
                                "\063\006\033\062\013\014"
                                "\r\n  WINDOW CONTROLS\r\n\r\n\033\062\017"
                                "  Alt-F1 ... Alt-F4     Select a window\r\n"
                                "  Alt-Enter             Maximize or restore\r\n"
                                "  Ctrl-Left / Right     Cycle windows\r\n"
                                "  Alt-T                 Return to text\r\n\r\n"
                                "  Type wreset in /w1 to clear all four.\r\n"))
        return 1;
    return coast(paths[1]) || fractal(paths[2]);
}
