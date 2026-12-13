#include <programs/user.h>
static const char *skip(const char *p)
{
    while (*p == ' ' || *p == '\t')
        p++;
    return p;
}
static int match(const char *p, const char *s)
{
    while (*s && *p == *s) {
        p++;
        s++;
    }
    p = skip(p);
    return !*s && (!*p || *p == 13);
}
int q9a_program(const char *args)
{
    const char *p = skip(args);
    unsigned path = 1;
    if (*p == '/') {
        if (p[1] != 'w' || p[2] < '1' || p[2] > '9')
            goto usage;
        unsigned n = p[3] >= '0' && p[3] <= '9' ? 4 : 3;
        if (p[n] && p[n] != ' ' && p[n] != 13)
            goto usage;
        char name[] = {'/', 'w', p[2], n == 4 ? p[3] : 0, 0};
        int64_t id = call(Q9A_I_OPEN, (uintptr_t)name, 3).value;
        if (id < 0)
            return 1;
        path = (unsigned)id;
        p = skip(p + n);
    }
    unsigned char cmd[14] = {27, 0x21};
    unsigned len = 2;
    if (p[0]=='t' && p[1]=='i' && p[2]=='t' && p[3]=='l' && p[4]=='e' &&
        (!p[5] || p[5]==13 || p[5]==' ')) {
        p = skip(p + 5);
        cmd[1] = 0x6f;
        for (unsigned i=2; i<sizeof cmd && *p && *p!=13; ++i)
            cmd[i] = *p++;
        return call3(Q9A_I_WRITE, path, (uintptr_t)cmd, sizeof cmd).value == sizeof cmd ? 0 : 1;
    }
    if (match(p, "mouse")) {
        struct q9a_mouse_state state;
        if (call4(Q9A_I_GETSTT, path, Q9A_SS_MOUSE, (uintptr_t)&state, sizeof state).value < 0)
            return 1;
        if (!state.connected) {
            put("No mouse connected\r\n");
            return 0;
        }
        put("Mouse "); number(state.x); put(","); number(state.y);
        put(" buttons "); number(state.buttons); put(" wheel ");
        if ((int32_t)state.wheel < 0) {
            put("-");
            number(0u - state.wheel);
        } else
            number(state.wheel);
        if (state.window) { put(" /w"); number(state.window); }
        put("\r\n");
        return 0;
    }
    if (match(p, "size")) {
        int64_t size = call(Q9A_I_GETSTT, path, Q9A_SS_WSIZE).value;
        if (size < 0)
            return 1;
        number(size & 65535);
        put(" x ");
        number(size >> 16);
        put("\r\n");
        return 0;
    }
    if (match(p, "text") || match(p, "g1") || match(p, "g2")) {
        cmd[1] = 0x71;
        cmd[2] = *p == 'g' ? p[1] - '0' : 0;
        len = 3;
    } else if (*p >= '0' && *p <= '9' && !match(p, "40") && !match(p, "80") && !match(p, "128")) {
        cmd[1] = 0x20;
        cmd[2] = 0;
        for (unsigned i = 3; i < 7; i++) {
            p = skip(p);
            if (*p < '0' || *p > '9')
                goto usage;
            unsigned n = 0;
            while (*p >= '0' && *p <= '9') {
                n = n * 10 + (*p++ - '0');
                if (n > 255)
                    goto usage;
            }
            cmd[i] = n;
        }
        if (!match(p, "") || cmd[5] < 4 || cmd[6] < 3 || cmd[3] + cmd[5] > 128 || cmd[4] + cmd[6] > 48)
            goto usage;
        cmd[7] = 15;
        cmd[8] = 0;
        len = 9;
    } else if (!match(p, "") && !match(p, "select")) {
        cmd[1] = 0x70;
        len = 3;
        if (match(p, "cascade"))
            cmd[2] = 8;
        else if (match(p, "mosaic"))
            cmd[2] = 7;
        else if (match(p, "grid"))
            cmd[2] = 0;
        else if (match(p, "horizontal"))
            cmd[2] = 1;
        else if (match(p, "vertical"))
            cmd[2] = 2;
        else if (match(p, "dev"))
            cmd[2] = 3;
        else if (match(p, "128"))
            cmd[2] = 4;
        else if (match(p, "80"))
            cmd[2] = 5;
        else if (match(p, "40"))
            cmd[2] = 6;
        else
            goto usage;
    }
    return call3(Q9A_I_WRITE, path, (uintptr_t)cmd, len).value == len ? 0 : 1;
usage:
    put("window [/w1..24] [select|size|title name|mouse|text|g1|g2|cascade|mosaic|grid|horizontal|vertical|dev|128|80|40|x y w h]\r\n");
    return 1;
}
