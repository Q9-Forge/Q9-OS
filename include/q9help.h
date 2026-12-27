#ifndef Q9_HELP_H
#define Q9_HELP_H
/* Q$Fork may append environment strings and tables after the command line. */
static inline int q9_help_requested(const char *args, unsigned size)
{
    if (!args) return 0;
    while (size && (*args == ' ' || *args == '\t')) { ++args; --size; }
    if (size < 2 || args[0] != '-' || args[1] != '?') return 0;
    args += 2;
    size -= 2;
    while (size && (*args == ' ' || *args == '\t')) { ++args; --size; }
    return !size || !*args || *args == '\r';
}
#endif
