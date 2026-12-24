/* SCF byte-stream policy. The caller owns the buffer, wait policy and ABI.
 * Pending reads resume with the same length and CR state. */
#ifndef Q9_SCF_STREAM_H
#define Q9_SCF_STREAM_H
#include <stdint.h>

#include "../../../include/q9scf_fields.h"

enum scf_action {
    SCF_LEFT = Q9A_EDIT_MOVELEFT, SCF_RIGHT = Q9A_EDIT_MOVERIGHT,
    SCF_HOME = Q9A_EDIT_MOVEBEG, SCF_LAST = Q9A_EDIT_MOVEEND,
    SCF_REPRINT = Q9A_EDIT_REPRINT, SCF_TRUNCATE = Q9A_EDIT_TRUNCATE,
    SCF_BACK = Q9A_EDIT_DELCHRL, SCF_UNDER = Q9A_EDIT_DELCHRU,
    SCF_WORD_LEFT = Q9A_EDIT_DELWRDL, SCF_WORD_RIGHT = Q9A_EDIT_DELWRDR,
    SCF_DELETE = Q9A_EDIT_DELINE, SCF_TOGGLE = Q9A_EDIT_INSRTMODE,
    SCF_END = Q9A_EDIT_ENDOREC, SCF_EOF = Q9A_EDIT_ENDOFILE,
    SCF_DATA, SCF_IGNORE
};
enum scf_result { SCF_MORE, SCF_RECORD, SCF_EMPTY_EOF };
struct scf_stream {
    uint8_t eor, upper, auto_lf, nulls, echo, backspace, erase, erase_line, bell;
    uint32_t *column;
    unsigned *cursor;
    uint8_t *insert;
    const uint8_t *nav;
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

static inline void scf_echo(const struct scf_stream *s, uint8_t c)
{
    if (s->echo) s->emit(s->context,c);
}

static inline void scf_tail(const struct scf_stream *s, const uint8_t *buf,
    unsigned start, unsigned length, unsigned cursor, unsigned old)
{
    if (!s->echo) return;
    unsigned i = start;
    while (i < length) scf_echo(s,buf[i++]);
    if (s->erase) while (i < old) { scf_echo(s,' '); ++i; }
    while (i > cursor) { scf_echo(s,s->backspace); --i; }
}

static inline int scf_space(uint8_t c) { return c == ' ' || c == 9; }

/* The cursor belongs to this read. Insert mode belongs to the open path.
 * Neither function changes raw input or interprets a user string pointer. */
static inline enum scf_result scf_edit(const struct scf_stream *s, uint8_t c,
    enum scf_action action, uint8_t *skip_lf, uint8_t *buf, unsigned *length,
    unsigned capacity, unsigned requested, int reserve_eor)
{
    int paired = *skip_lf && c == 10;
    *skip_lf = c == 13;
    if (paired || action == SCF_IGNORE) return SCF_MORE;
    unsigned n = *length, at = s->cursor ? *s->cursor : n;
    if (at > n) at = n;
    unsigned left = at, right = at;
    switch (action) {
    case SCF_EOF:
        return n ? SCF_MORE : SCF_EMPTY_EOF;
    case SCF_END:
        if (n >= capacity) return SCF_MORE;
        buf[(*length)++] = s->eor;
        if (s->echo) scf_cooked(s,s->eor);
        return SCF_RECORD;
    case SCF_DATA: {
        int grow = at == n || !s->insert || *s->insert;
        if (grow && (n >= capacity || (reserve_eor && n+1 == capacity))) {
            if (s->bell) scf_echo(s,s->bell);
            return SCF_MORE;
        }
        if (grow) {
            for (unsigned i=n; i>at; --i) buf[i] = buf[i-1];
            ++*length;
        }
        buf[at] = scf_case(s,c);
        if (s->echo) scf_cooked(s,buf[at]);
        ++at;
        if (grow) scf_tail(s,buf,at,*length,at,n);
        if (s->cursor) *s->cursor = at;
        return *length >= requested ? SCF_RECORD : SCF_MORE;
    }
    case SCF_LEFT: case SCF_HOME:
        while (at) {
            --at;
            scf_echo(s,s->backspace);
            if (action == SCF_LEFT) break;
        }
        break;
    case SCF_RIGHT: case SCF_LAST:
        while (at < n) {
            scf_echo(s,buf[at++]);
            if (action == SCF_RIGHT) break;
        }
        break;
    case SCF_REPRINT:
        if (s->echo) {
            scf_cooked(s,s->eor);
            for (unsigned i=0; i<at; ++i) scf_cooked(s,buf[i]);
        }
        break;
    case SCF_TOGGLE:
        if (s->insert) *s->insert = *s->insert ? 0 : 255;
        break;
    case SCF_BACK: if (left) --left; break;
    case SCF_UNDER: if (right < n) ++right; break;
    case SCF_WORD_LEFT:
        while (left && scf_space(buf[left-1])) --left;
        while (left && !scf_space(buf[left-1])) --left;
        break;
    case SCF_WORD_RIGHT:
        while (right < n && scf_space(buf[right])) ++right;
        while (right < n && !scf_space(buf[right])) ++right;
        break;
    case SCF_TRUNCATE: right = n; break;
    case SCF_DELETE: left = 0; right = n; break;
    default: return SCF_MORE;
    }
    if (left < right) {
        unsigned removed = right-left;
        for (unsigned i=right; i<n; ++i) buf[i-removed] = buf[i];
        *length -= removed;
        if (s->echo && action == SCF_DELETE && !s->erase_line)
            scf_cooked(s,s->eor);
        else {
            while (at > left) { --at; scf_echo(s,s->backspace); }
            scf_tail(s,buf,left,*length,left,n);
        }
        at = left;
    }
    if (s->cursor) *s->cursor = at;
    return SCF_MORE;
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
