/* Benchmark the window protocol through Q9 only. Rates count completed
 * synchronous writes, including composition but excluding result output. */
#include <programs/user.h>

/* Each 10-row block fits a single 4096-byte Q9 write. */
static unsigned char strips[20][8 + 320 * 10];
static unsigned path;
static int send_bytes(const void *data, unsigned size)
{
    return call3(Q9A_I_WRITE, path, (uintptr_t)data, size).value == size;
}
static uint64_t now(void) { return call(Q9A_TICKS, 0, 0).value; }
struct sample {
    unsigned count;
    uint64_t ticks;
};
static void report(const char *name, struct sample result, unsigned units)
{
    put(name);
    number((uint64_t)result.count * units * 100 / result.ticks);
    put(" /s   (");
    number(result.count);
    put(" operations in ");
    number(result.ticks);
    put(" ticks)\r\n");
}
/* Use the existing wstack procedure so the timed loop contains no shell,
 * process launches, setup or output other than the focus requests. */
static int stack_test(void)
{
    unsigned windows[4];
    const unsigned char select[] = {27, 0x21};
    for (unsigned i = 0; i < 4; ++i) {
        char name[] = {'/', 'w', '1' + i, 0};
        int64_t fd = call(Q9A_I_OPEN, (uintptr_t)name, 2).value;
        if (fd < 0)
            return 1;
        windows[i] = fd;
        unsigned size = i == 3 ? (40 | (10 << 16)) : (78 | (30 << 16));
        if (call(Q9A_I_GETSTT, fd, Q9A_SS_WSIZE).value != size) {
            put("Run wstack before gfxbench stack.\r\n");
            return 1;
        }
    }
    /* Warm up and start each sample with /w4 in front. */
    for (unsigned i = 0; i < 4; ++i) {
        path = windows[i];
        if (!send_bytes(select, sizeof select))
            return 1;
    }
    uint64_t start = now(), elapsed;
    unsigned n = 0;
    do {
        for (unsigned i = 0; i < 4; ++i) {
            path = windows[i];
            if (!send_bytes(select, sizeof select))
                return 1;
        }
        n += 4;
        elapsed = now() - start;
    } while (elapsed < 100 && n < 100000);
    path = windows[0];
    if (!send_bytes(select, sizeof select) || !elapsed)
        return 1;
    report("Window switches ", (struct sample){n, elapsed}, 1);
    return 0;
}
int q9a_program(const char *args)
{
    while (*args == ' ' || *args == '\t')
        ++args;
    if (*args && *args != '\r') {
        const char *option = "stack";
        while (*option && *option == *args) {
            ++args;
            ++option;
        }
        while (*args == ' ' || *args == '\t')
            ++args;
        if (!*option && (!*args || *args == '\r'))
            return stack_test();
        put("Usage: gfxbench [stack]\r\n");
        return 1;
    }
    int64_t fd = call(Q9A_I_OPEN, (uintptr_t)"/w1", 2).value;
    if (fd < 0)
        return 1;
    path = fd;
    if (call(Q9A_I_GETSTT, path, Q9A_SS_WSIZE).value != (80 | (24 << 16))) {
        put("Select /w1 and use w80 before running gfxbench.\r\n");
        return 1;
    }
    static const unsigned char text[] = {27, 0x71, 0, 5, 0x21, 12};
    static const unsigned char begin[] = {27, 0x21, 27, 0x71, 0, 5, 0x20, 12};
    static const unsigned char graphics[] = {27, 0x71, 2};
    unsigned char line[80], bar[] = {27, 0x77, 0, 96, 68, 0, 223, 131, 1, 27, 0x7a};
    unsigned char copy[] = {27, 0x7d, 0, 0, 0, 0, 128, 64, 0, 192, 68, 27, 0x7a};
    static unsigned char sprite[9 + 32 * 32 + 2] = {27, 0x7e, 0, 144, 84, 0, 32, 32, 0};
    for (int y = -16; y < 16; ++y)
        for (int x = -16; x < 16; ++x)
            sprite[9 + (y + 16) * 32 + x + 16] = x * x + y * y < 225 ? 14 : 0;
    sprite[sizeof sprite - 2] = 27;
    sprite[sizeof sprite - 1] = 0x7a;
    struct sample results[6];
    for (unsigned i = 0; i < 20; ++i) {
        unsigned char *block = strips[i];
        block[0] = 27;
        block[1] = 0x79;
        block[5] = 1;
        block[6] = 64;
        block[7] = 10;
        for (unsigned j = 0; j < 3200; ++j)
            block[8 + j] = (j % 320 + j / 320 + i * 10) & 255;
    }
    if (!send_bytes(begin, sizeof begin))
        goto failed;
    for (unsigned test = 0; test < 6; ++test) {
        if (test == 1) {
            unsigned char bottom[] = {2, 32, 55};
            if (!send_bytes(bottom, sizeof bottom))
                goto failed;
        }
        if (test == 2 && !send_bytes(graphics, sizeof graphics))
            goto failed;
        unsigned count = 0;
        uint64_t start = now(), elapsed;
        do {
            if (test < 2) {
                /* Change every glyph. Home+79 cells or 78 cells+CR+LF. */
                for (unsigned x = 0; x < 80; ++x)
                    line[x] = 'A' + (x + count) % 26;
                if (!test)
                    line[0] = 1;
                else {
                    line[78] = 13;
                    line[79] = 10;
                }
                if (!send_bytes(line, sizeof line))
                    goto failed;
            } else if (test == 2) {
                bar[8] = 1 + count % 254;
                if (!send_bytes(bar, sizeof bar))
                    goto failed;
            } else if (test == 3) {
                for (unsigned i = 0; i < 20; ++i) {
                    unsigned char *block = strips[(i + count) % 20];
                    block[4] = 10 * i;
                    if (!send_bytes(block, sizeof strips[0]))
                        goto failed;
                }
                if (!send_bytes("\033\172", 2))
                    goto failed;
            } else if (test == 4) {
                copy[4] = (count & 1) * 64;
                if (!send_bytes(copy, sizeof copy))
                    goto failed;
            } else {
                sprite[9 + 16 * 32 + 16] = 1 + count % 254;
                if (!send_bytes(sprite, sizeof sprite))
                    goto failed;
            }
            ++count;
            elapsed = now() - start;
        } while (elapsed < 100 && count < 100000);
        if (!elapsed)
            goto failed;
        results[test] = (struct sample){count, elapsed};
    }
    if (!send_bytes(text, sizeof text))
        return 1;
    put("gfxbench  /w1  80x24  G2 320x200  100 ticks/s\r\n");
    report("Text chars     ", results[0], 79);
    report("Scroll lines   ", results[1], 1);
    report("128x64 fills   ", results[2], 1);
    report("Full frames    ", results[3], 1);
    report("128x64 copies  ", results[4], 1);
    report("32x32 sprites  ", results[5], 1);
    return 0;
failed:
    send_bytes(text, sizeof text);
    put("gfxbench output or timer failed\r\n");
    return 1;
}
