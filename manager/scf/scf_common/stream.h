/* SCF byte-stream policy. The caller owns the buffer, wait policy and ABI.
 * Pending reads resume with the same length and CR state. */
#ifndef Q9_SCF_STREAM_H
#define Q9_SCF_STREAM_H
#include <stdint.h>

enum scf_action { SCF_DATA, SCF_IGNORE, SCF_END, SCF_EOF, SCF_BACK, SCF_DELETE };
enum scf_result { SCF_MORE, SCF_RECORD, SCF_EMPTY_EOF };
struct scf_stream {
    uint8_t eor, upper, auto_lf, nulls, echo, backspace, erase, erase_line, bell;
    uint32_t *column;
    void *context;
    unsigned (*emit)(void *, uint8_t);
};

static inline uint8_t scf_case(const struct scf_stream *s, uint8_t c)
{
    return s->upper && c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c;
}

static inline unsigned scf_cooked(const struct scf_stream *s, uint8_t c)
{
    c = scf_case(s, c);
    unsigned error = s->emit(s->context, c);
    if (error) return error;
    if (c == s->eor) {
        if (s->auto_lf) error = s->emit(s->context, 10);
        for (unsigned i = 0; !error && i < s->nulls; ++i)
            error = s->emit(s->context, 0);
        if (s->column) *s->column = 0;
    } else if (s->column) ++*s->column;
    return error;
}

static inline unsigned scf_output(const struct scf_stream *s, const uint8_t *bytes,
                                  unsigned count, int line, unsigned *sent)
{
    *sent = 0;
    while (*sent < count) {
        uint8_t c = bytes[*sent];
        unsigned error = line ? scf_cooked(s,c) : s->emit(s->context,c);
        if (error) return error;
        ++*sent;
        if (line && c == s->eor) break;
    }
    return 0;
}

/* Mapping is supplied by the path options. Reserve the final byte of a
 * bounded edit buffer for EOR even when the caller requests a longer line. */
static inline enum scf_result scf_edit(const struct scf_stream *s, uint8_t c,
    enum scf_action action, uint8_t *skip_lf, uint8_t *buf, unsigned *length,
    unsigned capacity, unsigned requested, int reserve_eor)
{
    int paired = *skip_lf && c == 10;
    *skip_lf = c == 13;
    if (paired || action == SCF_IGNORE) return SCF_MORE;
    if (action == SCF_EOF) return *length ? SCF_MORE : SCF_EMPTY_EOF;
    if (action == SCF_BACK || action == SCF_DELETE) {
        unsigned n = action == SCF_DELETE ? *length : *length != 0;
        *length -= n;
        if (n && s->echo && action == SCF_DELETE && !s->erase_line)
            scf_cooked(s,s->eor);
        else if (s->echo) while (n--) {
            s->emit(s->context,s->backspace);
            if (s->erase) {
                s->emit(s->context,' ');
                s->emit(s->context,s->backspace);
            }
        }
        return SCF_MORE;
    }
    c = action == SCF_END ? s->eor : scf_case(s,c);
    if (*length >= capacity || (reserve_eor && c != s->eor && *length + 1 == capacity)) {
        if (s->echo && s->bell) s->emit(s->context,s->bell);
        return SCF_MORE;
    }
    buf[(*length)++] = c;
    if (s->echo) scf_cooked(s,c);
    return c == s->eor || *length >= requested ? SCF_RECORD : SCF_MORE;
}

/* Negative input results belong to the binding (wait, EOF or signal).
 * A null stream means binary input. Never map or echo raw bytes. */
static inline int scf_input(void *ctx, int (*next)(void *, enum scf_action *),
    const struct scf_stream *stream, uint8_t *skip_lf, uint8_t *buf,
    unsigned *length, unsigned capacity, unsigned requested, int reserve_eor)
{
    while (*length < requested) {
        enum scf_action action = SCF_DATA;
        int c = next(ctx,stream ? &action : 0);
        if (c < 0) return c;
        if (!stream) {
            if (*length >= capacity) break;
            buf[(*length)++] = (uint8_t)c;
        } else if (scf_edit(stream,c,action,skip_lf,buf,length,capacity,
                            requested,reserve_eor) != SCF_MORE) break;
    }
    return 0;
}
#endif
