/* Native SCF: descriptor-provided path/LU options, raw I/O and cooked subset. */
#include "io.h"
#include "abi.h"
struct path { unsigned int open, length, mode; unsigned char line[256]; struct q9a_scf_path_options options; };
struct state {
    struct q9a_char_ops driver;
    struct q9a_scf_path_options defaults;
    struct q9a_scf_lu_options unit;
    struct path paths[64];
    unsigned char redraw[64];
    unsigned char output[1024];
    unsigned int skip_lf, reader;
};
_Static_assert(sizeof(struct path) == 832, "descriptor path allocation size");
_Static_assert(sizeof(struct state) <= Q9A_SCF_STATE_SIZE, "SCF state capacity");
static void copy(void *destination, const void *source, size_t count)
{ unsigned char *d = destination; const unsigned char *s = source; while (count--) *d++ = *s++; }
static void byte(struct state *s, unsigned char c) { s->driver.write(s->driver.state, c); }
/* Only WritLn uses staging. Echo and byte-only devices remain immediate. */
static void emit(struct state *s, unsigned char c, unsigned *used)
{
    if (!used) { byte(s,c); return; }
    s->output[(*used)++] = c;
    if (*used == sizeof(s->output)) {
        s->driver.write_span(s->driver.state,s->output,*used);
        *used = 0;
    }
}
static void formatted(struct state *s, struct path *p, unsigned char c, unsigned *used)
{
    const struct q9a_scf_path_options *o = &p->options;
    if (o->pd_case && c >= 'a' && c <= 'z') c -= 'a'-'A';
    emit(s, c, used);
    if (c == o->pd_eorch) {
        if (o->pd_alf) emit(s, 10, used);
        for (unsigned int i = 0; i < o->pd_nulls; i++) emit(s, 0, used);
        p->options.pd_col = 0;
    } else p->options.pd_col++;
}
static int open_path(void *ctx, unsigned int path, unsigned int mode)
{
    struct state *s = ctx;
    if (path >= 64 || s->paths[path].open || mode < 1 || mode > 3) return -203;
    struct path *p = &s->paths[path];
    p->open = 1; p->mode = mode; p->length = 0;
    copy(&p->options, &s->defaults, sizeof(p->options)); return 0;
}
static int deliver(struct path *p, unsigned char *out, unsigned int count)
{
    unsigned int n = p->length < count ? p->length : count;
    for (unsigned int i = 0; i < n; i++) out[i] = p->line[i];
    for (unsigned int i = n; i < p->length; i++) p->line[i-n] = p->line[i];
    p->length -= n; return (int)n;
}
static int read_path(void *ctx, unsigned int path, void *buffer, unsigned int count, int line)
{
    struct state *s = ctx;
    if (path >= 64 || !s->paths[path].open) return -201;
    struct path *p = &s->paths[path];
    struct q9a_scf_path_options *o = &p->options;
    if (!(p->mode & 1)) return -203;
    if (!count) return 0;
    if (s->reader && s->reader != path+1) return Q9A_IO_AGAIN;
    unsigned char *out = buffer;
    if (s->redraw[path]) {
        s->redraw[path] = 0;
        if (line && o->pd_echo) for (unsigned int i=0;i<p->length;i++) byte(s,p->line[i]);
    }
    if (!line) {
        unsigned int n = 0;
        while (n < count) {
            int c = s->driver.read(s->driver.state); if (c < 0) break;
            if ((s->unit.v_intr && c == s->unit.v_intr) || (s->unit.v_quit && c == s->unit.v_quit)) {
                p->length=0; s->reader=0; return c == s->unit.v_intr ? Q9A_IO_INTR : Q9A_IO_QUIT;
            }
            out[n++] = (unsigned char)c;
        }
        return n ? (int)n : Q9A_IO_AGAIN;
    }
    if (p->length >= count || (p->length && p->line[p->length-1] == o->pd_eorch)) { s->reader=0; return deliver(p, out, count); }
    s->reader=path+1;
    for (;;) {
        int c = s->driver.read(s->driver.state);
        if (c < 0) return Q9A_IO_AGAIN;
        if ((s->unit.v_intr && c == s->unit.v_intr) || (s->unit.v_quit && c == s->unit.v_quit)) {
            p->length=0; s->reader=0; return c == s->unit.v_intr ? Q9A_IO_INTR : Q9A_IO_QUIT;
        }
        if (s->skip_lf) { s->skip_lf=0; if (c == 10) continue; }
        s->skip_lf = c == 13;
        if ((c > 0 && c < 32) || c == 127) {
            const struct q9a_inmap *map = &o->pd_inmap[c == 127 ? 31 : (unsigned int)c - 1];
            if (map->type == Q9A_MAP_IGNORE) continue;
            if (map->type == Q9A_MAP_EDIT) {
                if (map->func_code == Q9A_EDIT_ENDOFILE) { if (o->pd_eofch && !p->length) { s->reader=0; return 0; } continue; }
                if (map->func_code == Q9A_EDIT_ENDOREC) c = o->pd_eorch;
                else {
                    unsigned int erase = map->func_code == Q9A_EDIT_DELINE ? p->length : p->length ? 1 : 0;
                    if (erase && o->pd_echo && map->func_code == Q9A_EDIT_DELINE && !o->pd_delete) {
                        formatted(s, p, o->pd_eorch, 0); p->length = 0; continue;
                    }
                    while (erase--) {
                        p->length--;
                        if (o->pd_echo) { byte(s, o->pd_bspch); if (o->pd_backsp) { byte(s, ' '); byte(s, o->pd_bspch); } }
                    }
                    continue;
                }
            }
        }
        if (o->pd_case && c >= 'a' && c <= 'z') c -= 'a'-'A';
        if (p->length >= sizeof(p->line)-1 && c != o->pd_eorch) {
            if (o->pd_echo && o->pd_bellch) byte(s, o->pd_bellch);
            continue;
        }
        p->line[p->length++] = (unsigned char)c;
        if (o->pd_echo) formatted(s, p, (unsigned char)c, 0);
        if (c == o->pd_eorch || p->length >= count) { s->reader=0; return deliver(p, out, count); }
    }
}
static int write_path(void *ctx, unsigned int path, const void *buffer, unsigned int count, int line)
{
    struct state *s = ctx;
    if (path >= 64 || !s->paths[path].open) return -201;
    struct path *p = &s->paths[path];
    if (!(p->mode & 2)) return -203;
    /* An intercept may print while ReadLn retains a partially edited line. */
    if (count) for (unsigned int i=0;i<64;i++)
        if (s->paths[i].open && s->paths[i].length) s->redraw[i]=1;
    const unsigned char *bytes = buffer;
    if (!line) {
        if (s->driver.write_span) {
            if (count) s->driver.write_span(s->driver.state, bytes, count);
        } else for (unsigned i = 0; i < count; i++) byte(s, bytes[i]);
        return (int)count;
    }
    unsigned used = 0, consumed = 0;
    unsigned *batch = s->driver.write_span ? &used : 0;
    while (consumed < count) {
        unsigned char c = bytes[consumed++];
        formatted(s, p, c, batch);
        if (c == p->options.pd_eorch) break;
    }
    if (used) s->driver.write_span(s->driver.state, s->output, used);
    return (int)consumed;
}
static void cancel_read(void *ctx, unsigned int path)
{
    struct state *s = ctx;
    if (path < sizeof(s->paths)/sizeof(s->paths[0])) {
        s->paths[path].length = s->redraw[path] = 0;
        if (s->reader==path+1) s->reader=0;
    }
}
static int close_path(void *ctx, unsigned int path)
{
    struct state *s = ctx;
    if (path >= 64 || !s->paths[path].open) return -201;
    cancel_read(ctx,path);
    s->paths[path].open = 0; return 0;
}
static int get_status(void *ctx, unsigned int path, unsigned int code, void *buffer, size_t size)
{
    struct state *s = ctx;
    if (path >= 64 || !s->paths[path].open) return -201;
    if (code != Q9A_SS_PATHOPT)
        return s->driver.get_status ? s->driver.get_status(s->driver.state, code, buffer, size) : -208;
    if (!buffer || size != sizeof(struct q9a_scf_path_options)) return -225;
    copy(buffer, &s->paths[path].options, size); return 0;
}
static int set_status(void *ctx, unsigned int path, unsigned int code, const void *buffer, size_t size)
{
    struct state *s = ctx;
    if (path >= 64 || !s->paths[path].open) return -201;
    if (code != Q9A_SS_PATHOPT) return -208;
    if (!buffer || size != sizeof(struct q9a_scf_path_options)) return -225;
    struct path *p = &s->paths[path];
    /* Do not change editing rules halfway through a pending line. */
    if (p->length) return -250;
    struct q9a_scf_path_options candidate;
    copy(&candidate, buffer, sizeof(candidate));
    if (candidate.pd_eorch != p->options.pd_eorch) return -225; /* read-only EOR */
    /* Column/error fields are runtime state; caller snapshots cannot overwrite them. */
    candidate.pd_col = 0; candidate.pd_err = 0;
    if (!q9a_scf_options_valid(&candidate, &s->unit)) return -225;
    if (candidate.pd_eofch) {
        const struct q9a_inmap *map = &candidate.pd_inmap[candidate.pd_eofch-1];
        if (map->type != Q9A_MAP_EDIT || map->func_code != Q9A_EDIT_ENDOFILE) return -225;
    }
    candidate.pd_col = p->options.pd_col; candidate.pd_err = p->options.pd_err;
    copy(&p->options, &candidate, sizeof(candidate)); return 0;
}
int q9a_scf_start(void *ctx, size_t size, const struct q9a_char_ops *driver,
    const struct q9a_scf_path_options *options, const struct q9a_scf_lu_options *unit, struct q9a_file_ops *ops)
{
    if (size < sizeof(struct state) || !driver || driver->abi != Q9A_IO_ABI || !q9a_scf_options_valid(options, unit)) return -1;
    unsigned char *p = ctx; for (size_t i = 0; i < sizeof(struct state); i++) p[i] = 0;
    struct state *s = ctx;
    copy(&s->driver, driver, sizeof(*driver)); copy(&s->defaults, options, sizeof(*options)); copy(&s->unit, unit, sizeof(*unit));
    ops->abi = Q9A_IO_ABI; ops->open = open_path; ops->read = read_path; ops->write = write_path; ops->close = close_path; ops->cancel = cancel_read; ops->getstat = get_status; ops->setstat = set_status;
    return 0;
}
