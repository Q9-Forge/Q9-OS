/* q9sh: a user process. Commands execute through Q$Fork/Q$Wait. */
#include "user.h"
/* Completed jobs keep only a bounded status history after kernel resources are freed. */
#define COMPLETED_JOBS 32
static struct result completed[COMPLETED_JOBS];
static unsigned int completed_head, completed_count;

static void remember(struct result result)
{
    if (completed_count == COMPLETED_JOBS) {
        completed_head = (completed_head + 1) % COMPLETED_JOBS; completed_count--;
    }
    completed[(completed_head + completed_count++) % COMPLETED_JOBS] = result;
}

static void reap_background(const char *line, unsigned int used)
{
    struct result result = call(Q9A_WAIT, 0, Q9A_WAIT_NOHANG);
    if (result.value <= 0) return;
    put("\r\n");
    do {
        remember(result);
        put("["); number((uint64_t)result.value); put("] Done (status ");
        number(result.extra); put(")\r\n");
        result = call(Q9A_WAIT, 0, Q9A_WAIT_NOHANG);
    } while (result.value > 0);
    put("q9> ");
    if (used) (void)call(Q9A_WRITE, (uintptr_t)line, used);
}

/* Parse before opening anything, so malformed input cannot create files. */
struct redirects { char names[3][128]; unsigned int mask; int64_t saved[3]; };
static int redirections(char *line, struct redirects *r)
{
    char *src = line, *dst = line; char quote = 0;
    r->mask = 0;
    for (unsigned int i = 0; i < 3; i++) r->saved[i] = -1;
    while (*src) {
        char c = *src++;
        if (quote) { *dst++ = c; if (c == quote) quote = 0; continue; }
        if (c == '\'' || c == '"') { quote = c; *dst++ = c; continue; }
        if (c != '<' && c != '>') { *dst++ = c; continue; }
        unsigned int target = c == '<' ? 0 : 1;
        if (c == '>' && *src == '>') { target = 2; src++; }
        if (r->mask & (1U << target)) return -1;
        while (*src == ' ' || *src == '\t') src++;
        unsigned int n = 0; char q = 0;
        if (*src == '\'' || *src == '"') q = *src++;
        while (*src && (q ? *src != q : (*src != ' ' && *src != '\t' && *src != '<' && *src != '>'))) {
            if (n + 1 == sizeof(r->names[target])) return -1;
            r->names[target][n++] = *src++;
        }
        if (!n || (q && *src != q)) return -1;
        if (q) src++;
        r->names[target][n] = 0; r->mask |= 1U << target;
        *dst++ = ' ';
    }
    *dst = 0;
    return quote ? -1 : 0;
}
static void restore_paths(struct redirects *r)
{
    for (unsigned int i = 0; i < 3; i++) if (r->saved[i] >= 0) {
        (void)call(Q9A_I_CLOSE, i, 0);
        (void)call(Q9A_I_DUP, (uint64_t)r->saved[i], 0);
        (void)call(Q9A_I_CLOSE, (uint64_t)r->saved[i], 0);
        r->saved[i] = -1;
    }
}
static int redirect_paths(struct redirects *r)
{
    for (unsigned int i = 0; i < 3; i++) if (r->mask & (1U << i)) {
        int64_t path = call(i ? Q9A_I_CREATE : Q9A_I_OPEN, (uintptr_t)r->names[i], i ? 2 : 1).value;
        if (path < 0) { restore_paths(r); return (int)path; }
        r->saved[i] = call(Q9A_I_DUP, i, 0).value;
        if (r->saved[i] < 0) { call(Q9A_I_CLOSE, (uint64_t)path, 0); restore_paths(r); return -200; }
        call(Q9A_I_CLOSE, i, 0);
        int64_t replacement = call(Q9A_I_DUP, (uint64_t)path, 0).value;
        call(Q9A_I_CLOSE, (uint64_t)path, 0);
        if (replacement != i) { restore_paths(r); return -200; }
    }
    return 0;
}

int q9a_program(const char *parameters)
{
    (void)parameters;
    char line[128]; unsigned int used = 0; int overflow = 0, last_cr = 0;
    put("Q9 ARM64 shell (EL0). Type help; Ctrl-A X exits QEMU.\r\nq9> ");
    for (;;) {
        reap_background(line, used);
        int c = (int)call(Q9A_READ, Q9A_READ_NOTIFY_CHILD, 0).value;
        if (c == Q9A_READ_CHILD) continue;
        if (c == '\n' && last_cr) { last_cr = 0; continue; }
        last_cr = c == '\r';
        if (c == 3) { used = 0; overflow = 0; put("^C\r\nq9> "); }
        else if (c == 4 && !used && !overflow) return 0;
        else if (c == 8 || c == 127) {
            if (used && !overflow) { used--; put("\b \b"); }
        } else if (c == '\r' || c == '\n') {
            put("\r\n"); line[used] = 0;
            char *command = line, *args;
            while (*command == ' ') command++;
            while (used && line[used - 1] == ' ') line[--used] = 0;
            int background = used && line[used - 1] == '&';
            if (background) {
                line[--used] = 0;
                while (used && line[used - 1] == ' ') line[--used] = 0;
            }
            struct redirects redirects;
            int syntax = redirections(command, &redirects);
            while (*command == ' ' || *command == '\t') command++;
            args = command;
            while (*args && *args != ' ') args++;
            if (*args) *args++ = 0;
            while (*args == ' ') args++;
            if (overflow) put("Command too long (127 characters maximum).\r\n");
            else if (syntax || (!*command && redirects.mask)) put("Invalid redirection syntax.\r\n");
            else if (redirect_paths(&redirects) < 0) put("Cannot redirect: unable to open/create file.\r\n");
            else if (equal(command, "help")) {
                put("version mfree (mem) mdir dir del dump ident tmode procs uptime echo sleep fault probe spin reboot halt\r\n");
                put("shell: command & | wait | kill pid | exit | < input > output >> errors\r\n");
                put("modules: unlink name; load is a disk command\r\n");
                put("directories: chd path | chx path | pwd [-x]\r\n");
                put("Q9-Tools options: mfree -e, mdir -e, dump -m init, ident -m init, procs -a, echo -n, sleep -s seconds\r\n");
            } else if (equal(command,"chd") || equal(command,"chx")) {
                if(background) put("Directory changes cannot run in the background.\r\n");
                else if(!*args) put("Usage: chd directory | chx directory\r\n");
                else {
                    struct result r=call(Q9A_I_CHDIR,(uintptr_t)args,equal(command,"chx")?Q9A_MODE_EXEC:0);
                    if(r.value<0) { put("Cannot change directory (error ");number((uint64_t)-r.value);put(").\r\n"); }
                }
            } else if (equal(command, "wait")) {
                struct result r;
                if (completed_count) {
                    r = completed[completed_head]; completed_head = (completed_head + 1) % COMPLETED_JOBS;
                    completed_count--;
                } else r = call(Q9A_WAIT, 0, 0);
                if (r.value < 0) put("No children.\r\n");
                else { put("Process "); number((uint64_t)r.value); put(" exited status "); number(r.extra); put("\r\n"); }
            } else if (equal(command, "kill")) {
                if (call(Q9A_SEND, decimal(args), Q9A_S_KILL).value < 0) put("Cannot signal process.\r\n");
            } else if (equal(command,"unlink")) {
                struct result result=call(Q9A_UNLOAD,(uintptr_t)args,0);
                if(result.value<0) { put("Module operation failed: "); number((uint64_t)-result.value); put("\r\n"); }
            } else if (equal(command, "exit")) { restore_paths(&redirects); return 0; }
            else if (*command) {
                if (equal(command, "mem")) command = "mfree";
                struct result r = fork_program_paths(command, args, 3);
                restore_paths(&redirects);
                if (r.value < 0) put("Cannot fork command: module not found or no process memory.\r\n");
                else if (background) { put("["); number((uint64_t)r.value); put("]\r\n"); }
                else {
                    struct result status = call(Q9A_WAIT, (uint64_t)r.value, 0);
                    if (status.value >= 0 && status.extra) {
                        put("Exit status "); number(status.extra); put("\r\n");
                    }
                }
            }
            restore_paths(&redirects);
            used = 0; overflow = 0; put("q9> ");
        } else if (c >= 32 && c <= 126) {
            if (used < sizeof(line) - 1 && !overflow) {
                char text[2] = {(char)c, 0}; line[used++] = (char)c; put(text);
            } else overflow = 1;
        }
    }
}
