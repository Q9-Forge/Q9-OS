/* Run the stock Q9-Tools window commands before IOMan is available.
 * Both the host compositor tests and the boot monitor supply the same
 * synchronous write and query callbacks. Only numbered demo paths exist. */
#pragma once
#include <programs/user.h>

static unsigned target;
static int wm_unit(const char *name)
{
    if (name[0] != '/' || name[1] != 'w' || name[2] < '1' || name[2] > '9') return -1;
    unsigned n = name[2] - '0';
    name += 3;
    if (*name >= '0' && *name <= '9') n = n * 10 + *name++ - '0';
    if (*name || n > WM_COUNT) return -1;
    /* Extend the manager's initial 20-unit grid on first use. */
    static unsigned initialized;
    if (n > WM_BASE && !(initialized & (1U << (n-1)))) {
        struct q9a_window_defaults defaults = {0};
        if (wm_query(Q9D_WINDOW_DEFAULTS, (uintptr_t)&defaults, n-1)) return -1;
        initialized |= 1U << (n-1);
    }
    return (int)n - 1;
}

struct result q9_program_service(unsigned op, uint64_t path, uint64_t a, uint64_t b, uint64_t c)
{
    if (op == Q9A_I_OPEN) {
        const char *name = (const char *)(uintptr_t)path;
        int id = strlen(name) == 5 && !memcmp(name, "/term", 5) ? 0 : wm_unit(name);
        return (struct result){id < 0 ? -1 : 3 + id, 0};
    }
    if (path != 1 && (path < 3 || path >= 3 + WM_COUNT)) return (struct result){-1, 0};
    unsigned id = path == 1 ? target : (unsigned)path - 3;
    if (op == Q9A_I_WRITE) {
        wm_command_write(id, (const char *)(uintptr_t)a, (unsigned)b, path == 1);
        return (struct result){b, 0};
    }
    if (op == Q9A_I_CLOSE) return (struct result){0, 0};
    if (op == Q9A_I_GETSTT) {
        if (a == Q9A_SS_DISPLAY_INFO)
            return (struct result){wm_query(Q9D_DISPLAY_INFO, b, c), 0};
        if (a == Q9A_SS_WSIZE) return (struct result){wm_query(Q9D_GRID, 0, id), 0};
        if (a == Q9A_SS_MOUSE || a == Q9A_SS_GPLIST)
            return (struct result){wm_query(a == Q9A_SS_MOUSE ? Q9D_MOUSE : Q9D_GP_LIST, b, c), 0};
    }
    return (struct result){-1, 0};
}

#define q9a_program window_command
#include "window/window.c"
#undef q9a_program
#define q9a_program display_command
#include "display/display.c"
#undef q9a_program
#define q9a_program gplist_command
#include "gplist/gplist.c"
#undef q9a_program

static int wm_equal(const char *s, const char *word)
{
    size_t n = strlen(s);
    return n == strlen(word) && !memcmp(s, word, n);
}

/* The script subset used by WinMan diagnostics. The monitor has resident
 * windows, so no process or device lifetime is inferred from these records. */
static int wm_demo_line(char *line, unsigned output)
{
    size_t n = strlen(line);
    if (!((n >= 7 && !memcmp(line, "window ", 7)) ||
          (n >= 8 && !memcmp(line, "display ", 8)) ||
          (n >= 5 && !memcmp(line, "echo ", 5)) ||
          (n >= 6 && !memcmp(line, "gplist", 6)))) return -1;
    target = output;
    for (size_t i = 0; i + 3 < n; ++i) {
        if (line[i] != '>' || line[i+1] != '/' || line[i+2] != 'w') continue;
        int id = wm_unit(line+i+1);
        if (id < 0) return 1;
        target = id;
        if (i && line[i-1] == '<') --i;
        while (i && line[i-1] == ' ') --i;
        line[i] = 0;
        break;
    }

    if (n >= 7 && !memcmp(line, "window ", 7)) return window_command(line+7);
    if (n >= 8 && !memcmp(line, "display ", 8)) return display_command(line+8);
    if (wm_equal(line, "gplist")) return gplist_command("");
    if (n >= 5 && !memcmp(line, "echo ", 5)) {
        put(line+5);
        put("\r\n");
        return 0;
    }
    return -1;
}
