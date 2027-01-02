/* Native SCF: descriptor-provided path/LU options, raw I/O and cooked subset. */
#include "../../../include/q9errno.h"
#include "../../../include/q9scf_native.h"
#include "terminal.h"
#include "line.h"
#include "../../../include/q9io_abi.h"
enum { TYPE_AHEAD = 256 };
struct path { unsigned int open, length, mode, cursor; unsigned char line[256]; struct q9a_scf_path_options options; };
struct state {
    struct q9a_char_ops driver;
    struct q9a_scf_path_options defaults;
    struct q9a_scf_lu_options unit;
    struct path paths[64];
    unsigned char redraw[64];
    unsigned char output[1024];
    uint8_t skip_lf;
    unsigned int reader;
    struct q9_scf_preset preset;
    uint8_t escape;
    /* Input taken from the driver while no process was reading. */
    unsigned ahead_head, ahead_count;
    unsigned char ahead[TYPE_AHEAD];
};
_Static_assert(sizeof(struct path) == 832, "descriptor path allocation size");
_Static_assert(sizeof(struct state) <= Q9A_SCF_STATE_SIZE, "SCF state capacity");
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
static int open_path(void *ctx, unsigned int path, unsigned int mode)
{
    struct state *s = ctx;
    if (path >= 64 || s->paths[path].open || mode < 1 || mode > 3) return -Q9_ERR_BMODE;
    struct path *p = &s->paths[path];
    p->open = 1; p->mode = mode; p->length = 0;
    scf_open_options(&p->options, &s->defaults, &s->unit); return 0;
}
static int deliver(struct path *p, unsigned char *out, unsigned int count)
{
    unsigned int n = p->length < count ? p->length : count;
    for (unsigned int i = 0; i < n; i++) out[i] = p->line[i];
    for (unsigned int i = n; i < p->length; i++) p->line[i-n] = p->line[i];
    p->length -= n; return (int)n;
}
struct scf_source { struct state *state; struct path *path; };

static int next_byte(struct state *s)
{
    if (!s->ahead_count) return s->driver.read(s->driver.state);
    int c = s->ahead[s->ahead_head];
    s->ahead_head = (s->ahead_head+1)%TYPE_AHEAD;
    --s->ahead_count;
    return c;
}
/* A full buffer leaves further input in the driver, so nothing is lost. */
static int waiting_signal(struct state *s, const struct path *p)
{
    if (!p->options.pd_intr && !p->options.pd_quit) return 0;
    while (s->ahead_count < TYPE_AHEAD) {
        int c = s->driver.read(s->driver.state);
        if (c < 0) break;
        s->ahead[(s->ahead_head+s->ahead_count++)%TYPE_AHEAD] = (unsigned char)c;
        unsigned signal = scf_signal(scf_character(&p->options,c,0));
        if (signal) return (int)signal;
    }
    return 0;
}
static int input_byte(void *ctx, enum scf_action *action)
{
    struct scf_source *source = ctx;
    struct state *s = source->state;
    int c = next_byte(s);
    if (c == Q9A_IO_EOF) return c;
    if (c < 0) return Q9A_IO_AGAIN;
    c = scf_character(&source->path->options, c, action);
    if (scf_signal(c)) {
        source->path->length = 0;
        s->reader = s->skip_lf = 0;
    }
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
        if (line && o->pd_echo) {
            /* Bytes of an unfinished character appear when it is complete. */
            unsigned held = scf_held(s->skip_lf,p->line,p->cursor);
            for (unsigned i=0;i<p->length;i++)
                if (i+held<p->cursor || i>=p->cursor) byte(s,p->line[i]);
            for (unsigned i=q9_utf8_columns(p->line,p->cursor,p->length);i;i--) byte(s,o->pd_bspch);
        }
    }
    struct scf_source source = {s,p};
    if (s->preset.breaks) {
        struct output sink = {s,0,0};
        struct scf_stream stream = scf_stream_for(o,&sink,emit_byte);
        int more = 0;
        int n = !line || count < 255 ? -Q9_ERR_PARAM :
            line_input(&source,input_byte,&stream,&s->skip_lf,&s->preset,&s->escape,&more);
        if (n == Q9A_IO_AGAIN) return n;
        if (n > 0) copy(out,s->preset.text,n);
        s->preset.breaks = s->escape = 0;
        if (more) return Q9A_IO_MORE | n;
        s->reader = 0;
        return n;
    }
    if (!line) {
        unsigned n = 0;
        int result = scf_input(&source,input_byte,0,0,out,&n,count,count,0);
        return (result == Q9A_IO_AGAIN || result == Q9A_IO_EOF) && n ? (int)n : result ? result : (int)n;
    }
    if (p->length >= count || (p->length && p->line[p->length-1] == o->pd_eorch)) { s->reader=0; return deliver(p, out, count); }
    struct output sink = {s,0,0};
    struct scf_stream stream = scf_stream_for(o,&sink,emit_byte);
    if (!p->length) p->cursor = 0;
    stream.cursor = &p->cursor;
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
/* What a WriteLn sends after tab, LF and padding expansion. Stop at the
 * span every device can take, the caller continues after a short count. */
static unsigned count_byte(void *ctx, uint8_t c)
{
    unsigned *used = ctx;
    (void)c;
    if (*used == Q9A_IO_SPAN) return 1;
    ++*used;
    return 0;
}
static unsigned cooked_size(struct path *p, const unsigned char *bytes, unsigned *count)
{
    uint32_t column = p->options.pd_col;
    unsigned used = 0, sent;
    struct scf_stream stream = scf_stream_for(&p->options,&used,count_byte);
    stream.column = &column;
    scf_output(&stream,bytes,*count,1,&sent);
    *count = sent;
    return used;
}
static int write_path(void *ctx, unsigned int path, const void *buffer, unsigned int count, int line)
{
    struct state *s = ctx;
    if (path >= 64 || !s->paths[path].open) return -201;
    struct path *p = &s->paths[path];
    if (!(p->mode & 2)) return -Q9_ERR_BMODE;
    /* All or nothing, so the kernel can repeat the same request. */
    if (count && s->driver.accepts) {
        unsigned size = line ? cooked_size(p,buffer,&count) : count;
        if (!s->driver.accepts(s->driver.state,size)) return Q9A_IO_AGAIN;
    }
    /* An intercept may print while ReadLn retains a partially edited line. */
    if (count) for (unsigned int i=0;i<64;i++)
        if (s->paths[i].open && s->paths[i].length) s->redraw[i]=1;
    const unsigned char *bytes = buffer;
    if (!line && s->driver.write_span) {
        if (count) s->driver.write_span(s->driver.state,bytes,count);
        return (int)count;
    }
    struct output sink = {s,0,line && s->driver.write_span};
    struct scf_stream stream = scf_stream_for(&p->options,&sink,emit_byte);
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
        if (s->reader==path+1) s->reader=s->preset.breaks=s->escape=0;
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
    if (code == Q9A_SCF_SIGNAL) return waiting_signal(s,&s->paths[path]);
    if (code == Q9A_SCF_AHEAD) return (int)s->ahead_count;
    if (code == Q9A_SCF_FLUSH) { s->ahead_head = s->ahead_count = 0; return 0; }
    if (code != Q9A_SS_PATHOPT)
        return s->driver.get_status ? s->driver.get_status(s->driver.state, code, buffer, size) : -208;
    if (!buffer || size != sizeof(struct q9a_scf_path_options)) return -225;
    copy(buffer, &s->paths[path].options, size); return 0;
}
static int set_status(void *ctx, unsigned int path, unsigned int code, const void *buffer, size_t size)
{
    struct state *s = ctx;
    if (path >= 64 || !s->paths[path].open) return -201;
    if (code == Q9A_SS_PRELOAD) {
        const struct q9_scf_preset *r = buffer;
        if (!(s->paths[path].mode & 1)) return -Q9_ERR_BMODE;
        if (size != sizeof(*r) || !valid_preset(r)) return -Q9_ERR_PARAM;
        if ((s->reader && s->reader != path+1) || s->paths[path].length) return -Q9_ERR_DEVBSY;
        copy(&s->preset,r,sizeof(*r));
        s->redraw[path] = s->escape = 0;
        s->reader = r->breaks ? path+1 : 0;
        return r->breaks ? Q9A_IO_MORE : 0;
    }
    if (code != Q9A_SS_PATHOPT)
        return s->driver.set_status ? s->driver.set_status(s->driver.state, code, buffer, size) : -208;
    if (!buffer || size != sizeof(struct q9a_scf_path_options)) return -225;
    struct path *p = &s->paths[path];
    /* Do not change editing rules halfway through a pending line. */
    if (p->length || s->reader==path+1) return -250;
    return scf_set_options(&p->options, &s->unit, buffer);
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
