/* Read or change the output level shared by all /snd streams. */
#include <programs/user.h>

int q9a_program(const char *args)
{
    while (*args == ' ') ++args;
    int set = *args && *args != '\r';
    unsigned level = 0;
    if (set) {
        if (*args < '0' || *args > '9') goto usage;
        do {
            level = level * 10 + (*args++ - '0');
            if (level > 100) goto usage;
        } while (*args >= '0' && *args <= '9');
        while (*args == ' ') ++args;
        if (*args && *args != '\r') goto usage;
    }
    int path = call(Q9A_I_OPEN, (uintptr_t)"/snd", 2).value;
    int rc = path;
    if (path >= 0) {
        if (set) rc = call3(Q9A_I_SETSTT, path, Q9A_SS_SND_MASTER, level).value;
        if (rc >= 0) rc = call(Q9A_I_GETSTT, path, Q9A_SS_SND_MASTER).value;
        call(Q9A_I_CLOSE, path, 0);
    }
    if (rc < 0) {
        put("volume: /snd error ");
        number(-rc);
        put("\r\n");
        return 1;
    }
    put("Master volume ");
    number(rc);
    put("%\r\n");
    return 0;
usage:
    put("Usage: volume [0-100]\r\n");
    return 1;
}
