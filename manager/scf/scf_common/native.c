/* Native SCF: descriptor-provided path/LU options, raw I/O and cooked subset. */
#include "../../../include/q9errno.h"
#include "../../../include/q9scf_native.h"
#include "stream.h"
#include "../../../include/q9io_abi.h"
struct path { unsigned int open, length, mode; unsigned char line[256]; struct q9a_scf_path_options options; };
struct state {
    struct q9a_char_ops driver;
    struct q9a_scf_path_options defaults;
    struct q9a_scf_lu_options unit;
    struct path paths[64];
    unsigned char redraw[64];
    unsigned char output[1024];
    uint8_t skip_lf;
    unsigned int reader;
};
_Static_assert(sizeof(struct path) == 832, "descriptor path allocation size");
_Static_assert(sizeof(struct state) <= Q9A_SCF_STATE_SIZE, "SCF state capacity");
static void copy(void *destination, const void *source, size_t count)
{ unsigned char *d = destination; const unsigned char *s = source; while (count--) *d++ = *s++; }
static void byte(struct state *s, unsigned char c) { s->driver.write(s->driver.state, c); }
/* Only WritLn uses staging. Echo and byte-only devices remain immediate. */
struct output { struct state *state; unsigned used; int batch; };
static unsigned emit_byte(void *ctx, uint8_t c)
{
    struct output *out = ctx;
    struct state *s = out->state;
    if (!out->batch) byte(s,c);
    else {
        s->output[out->used++] = c;
        if (out->used == sizeof(s->output)) {
            s->driver.write_span(s->driver.state, s->output, out->used);
            out->used = 0;
        }
    }
    return 0;
}
static struct scf_stream stream_for(struct output *out, struct q9a_scf_path_options *o)
{
    return (struct scf_stream){
        .eor = o->pd_eorch, .upper = o->pd_case, .auto_lf = o->pd_alf, .nulls = o->pd_nulls,
        .echo = o->pd_echo, .backspace = o->pd_bspch, .erase = o->pd_backsp,
        .erase_line = o->pd_delete, .bell = o->pd_bellch, .column = &o->pd_col,
        .context = out, .emit = emit_byte
    };
}
static enum scf_action mapped(const struct q9a_scf_path_options *o, unsigned c)
{
    if ((!c || c >= 32) && c != 127) return SCF_DATA;
    const struct q9a_inmap *map = &o->pd_inmap[c == 127 ? 31 : c - 1];
    if (map->type == Q9A_MAP_IGNORE) return SCF_IGNORE;
    if (map->type != Q9A_MAP_EDIT) return SCF_DATA;
    if (map->func_code == Q9A_EDIT_ENDOFILE) return o->pd_eofch ? SCF_EOF : SCF_IGNORE;
    if (map->func_code == Q9A_EDIT_ENDOREC) return SCF_END;
    return map->func_code == Q9A_EDIT_DELINE ? SCF_DELETE : SCF_BACK;
}
static int open_path(void *ctx, unsigned int path, unsigned int mode)
{
    struct state *s = ctx;
    if (path >= 64 || s->paths[path].open || mode < 1 || mode > 3) return -Q9_ERR_BMODE;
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
struct scf_source { struct state *state; struct path *path; };

static int input_byte(void *ctx, enum scf_action *action)
{
    struct scf_source *source = ctx;
    struct state *s = source->state;
    int c = s->driver.read(s->driver.state);
    if (c == Q9A_IO_EOF) return c;
    if (c < 0) return Q9A_IO_AGAIN;
    if ((s->unit.v_intr && c == s->unit.v_intr) || (s->unit.v_quit && c == s->unit.v_quit)) {
        source->path->length = 0;
        s->reader = 0;
        return c == s->unit.v_intr ? Q9A_IO_INTR : Q9A_IO_QUIT;
    }
    if (action) *action = mapped(&source->path->options,c);
    return c;
}
static int read_path(void *ctx, unsigned int path, void *buffer, unsigned int count, int line)
{
    struct state *s = ctx;
    if (path >= 64 || !s->paths[path].open) return -201;
    struct path *p = &s->paths[path];
    struct q9a_scf_path_options *o = &p->options;
    if (!(p->mode & 1)) return -Q9_ERR_BMODE;
    if (!count) return 0;
    if (s->reader && s->reader != path+1) return Q9A_IO_AGAIN;
    unsigned char *out = buffer;
    if (s->redraw[path]) {
        s->redraw[path] = 0;
        if (line && o->pd_echo) for (unsigned int i=0;i<p->length;i++) byte(s,p->line[i]);
    }
    struct scf_source source = {s,p};
    if (!line) {
        unsigned n = 0;
        int result = scf_input(&source,input_byte,0,0,out,&n,count,count,0);
        return (result == Q9A_IO_AGAIN || result == Q9A_IO_EOF) && n ? (int)n : result ? result : (int)n;
    }
    if (p->length >= count || (p->length && p->line[p->length-1] == o->pd_eorch)) { s->reader=0; return deliver(p, out, count); }
    struct output sink = {s,0,0};
    struct scf_stream stream = stream_for(&sink,o);
    s->reader=path+1;
    int result = scf_input(&source,input_byte,&stream,&s->skip_lf,p->line,
                           &p->length,sizeof(p->line),count,1);
    if (result == Q9A_IO_EOF) {
        s->reader = 0;
        return p->length ? deliver(p, out, count) : result;
    }
    if (result) return result;
    s->reader = 0;
    return deliver(p,out,count);
}
static int write_path(void *ctx, unsigned int path, const void *buffer, unsigned int count, int line)
{
    struct state *s = ctx;
    if (path >= 64 || !s->paths[path].open) return -201;
    struct path *p = &s->paths[path];
    if (!(p->mode & 2)) return -Q9_ERR_BMODE;
    /* An intercept may print while ReadLn retains a partially edited line. */
    if (count) for (unsigned int i=0;i<64;i++)
        if (s->paths[i].open && s->paths[i].length) s->redraw[i]=1;
    const unsigned char *bytes = buffer;
    if (!line && s->driver.write_span) {
        if (count) s->driver.write_span(s->driver.state,bytes,count);
        return (int)count;
    }
    struct output sink = {s,0,line && s->driver.write_span};
    struct scf_stream stream = stream_for(&sink,&p->options);
    unsigned consumed;
    scf_output(&stream,bytes,count,line,&consumed);
    if (sink.used) s->driver.write_span(s->driver.state,s->output,sink.used);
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
