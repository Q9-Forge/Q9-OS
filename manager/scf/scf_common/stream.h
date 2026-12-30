/* SCF byte-stream policy. The caller owns the buffer, wait policy and ABI.
 * Pending reads resume with the same length and CR state. */
#ifndef Q9_SCF_STREAM_H
#define Q9_SCF_STREAM_H
#include <stdint.h>

#include "../../../include/q9scf_fields.h"
#include "../../../include/q9utf8.h"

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
/* Input state between two bytes. Zero is idle. The bytes of a character are
 * echoed together, because a terminal cannot show half a character. */
enum {
    SCF_SKIP_LF = 1,    /* a CR came, drop the LF of the pair */
    SCF_HELD = 0x40,    /* plus the number of bytes before the cursor not echoed yet */
    SCF_DROP = 0x80,    /* plus the number of bytes left of a character that did not fit */
    SCF_COUNT = 3
};
enum scf_result { SCF_MORE, SCF_RECORD, SCF_EMPTY_EOF };
struct scf_stream {
    uint8_t eor, upper, auto_lf, nulls, echo, backspace, erase, erase_line, bell;
    uint8_t tab, tab_size;  /* WriteLn shows this character as spaces, zero is off */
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
    } else if (s->column && (c & 0xc0) != 0x80) ++*s->column; /* UTF-8: one column per character */
    return error;
}

/* Spaces up to the next tab stop. Without a tab size or a column it is one space. */
static inline unsigned scf_tab(const struct scf_stream *s)
{
    unsigned error = 0, n = s->tab_size && s->column ? s->tab_size - *s->column % s->tab_size : 1;
    while (n-- && !error) error = scf_cooked(s,' ');
    return error;
}

static inline unsigned scf_output(const struct scf_stream *s, const uint8_t *bytes,
                                  unsigned count, int line, unsigned *sent)
{
    *sent = 0;
    while (*sent < count) {
        uint8_t c = bytes[*sent];
        unsigned error = !line ? s->emit(s->context,c) :
                         s->tab && c == s->tab ? scf_tab(s) : scf_cooked(s,c);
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

/* Show the text behind the cursor and return to it. old counts the columns it had. */
static inline void scf_tail(const struct scf_stream *s, const uint8_t *buf,
    unsigned at, unsigned length, unsigned old)
{
    if (!s->echo) return;
    unsigned columns = q9_utf8_columns(buf,at,length);
    for (unsigned i = at; i < length; ++i) scf_echo(s,buf[i]);
    if (s->erase) while (columns < old) { scf_echo(s,' '); ++columns; }
    while (columns--) scf_echo(s,s->backspace);
}

/* Number of bytes held back before the cursor. Ignore a state that the buffer outlived. */
static inline unsigned scf_held(unsigned state, const uint8_t *buf, unsigned at)
{
    unsigned held = state & SCF_HELD ? state & SCF_COUNT : 0;
    return held && held <= at && q9_utf8_need(buf[at-held]) > held ? held : 0;
}

/* Show held bytes, complete or not, and the text they moved. */
static inline void scf_show(const struct scf_stream *s, const uint8_t *buf,
    unsigned held, unsigned at, unsigned length)
{
    if (!held || !s->echo) return;
    if (s->column) *s->column += q9_utf8_columns(buf,at-held,at);
    for (unsigned i = at-held; i < at; ++i) scf_echo(s,buf[i]);
    scf_tail(s,buf,at,length,0);
}

static inline int scf_space(uint8_t c) { return c == ' ' || c == 9; }

/* The cursor belongs to this read. Insert mode belongs to the open path.
 * Neither function changes raw input or interprets a user string pointer. */
static inline enum scf_result scf_edit(const struct scf_stream *s, uint8_t c,
    enum scf_action action, uint8_t *skip_lf, uint8_t *buf, unsigned *length,
    unsigned capacity, unsigned requested, int reserve_eor)
{
    unsigned state = *skip_lf, n = *length, at = s->cursor ? *s->cursor : n;
    if (at > n) at = n;
    unsigned held = scf_held(state,buf,at);
    if (action == SCF_IGNORE && held) return SCF_MORE;
    *skip_lf = c == 13 ? SCF_SKIP_LF : 0;
    if ((state == SCF_SKIP_LF && c == 10) || action == SCF_IGNORE) return SCF_MORE;
    if ((state & SCF_DROP) && action == SCF_DATA && (c & 0xc0) == 0x80) {
        if ((state & SCF_COUNT) > 1) *skip_lf = state-1;
        return SCF_MORE;
    }
    if (held) {
        uint8_t lead = buf[at-held];
        if (action == SCF_DATA && n < capacity && q9_utf8_next(lead,held,c)) {
            for (unsigned i=n; i>at; --i) buf[i] = buf[i-1];
            buf[at++] = c;
            *length = ++n;
            if (s->cursor) *s->cursor = at;
            if (++held == q9_utf8_need(lead) || n >= requested) scf_show(s,buf,held,at,n);
            else *skip_lf = SCF_HELD | held;
            return n >= requested ? SCF_RECORD : SCF_MORE;
        }
        scf_show(s,buf,held,at,n);
    }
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
        /* Overwriting replaces one character, whatever its length. */
        unsigned old = at == n || !s->insert || *s->insert ? 0 : q9_utf8_size(buf+at,n-at);
        unsigned need = q9_utf8_need(c), room = reserve_eor ? need+1 : 1;
        if (n-old+room > capacity) {
            if (s->bell) scf_echo(s,s->bell);
            if (need > 1) *skip_lf = SCF_DROP | (need-1);
            return SCF_MORE;
        }
        for (unsigned i=at+old; old > 1 && i<n; ++i) buf[i-old+1] = buf[i];
        for (unsigned i=n; !old && i>at; --i) buf[i] = buf[i-1];
        *length = n = n-old+1;
        buf[at++] = scf_case(s,c);
        if (s->cursor) *s->cursor = at;
        if (need > 1 && n < requested) *skip_lf = SCF_HELD | 1;
        else {
            if (s->echo) scf_cooked(s,buf[at-1]);
            if (!old) scf_tail(s,buf,at,n,0);
        }
        return n >= requested ? SCF_RECORD : SCF_MORE;
    }
    case SCF_LEFT: case SCF_HOME:
        while (at) {
            at -= q9_utf8_back(buf,at);
            scf_echo(s,s->backspace);
            if (action == SCF_LEFT) break;
        }
        break;
    case SCF_RIGHT: case SCF_LAST:
        while (at < n) {
            for (unsigned i=q9_utf8_size(buf+at,n-at); i; --i) scf_echo(s,buf[at++]);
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
    case SCF_BACK: if (left) left -= q9_utf8_back(buf,left); break;
    case SCF_UNDER: if (right < n) right += q9_utf8_size(buf+right,n-right); break;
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
        unsigned removed = right-left, columns = q9_utf8_columns(buf,left,n);
        unsigned back = q9_utf8_columns(buf,left,at);
        for (unsigned i=right; i<n; ++i) buf[i-removed] = buf[i];
        *length -= removed;
        if (s->echo && action == SCF_DELETE && !s->erase_line)
            scf_cooked(s,s->eor);
        else {
            while (back--) scf_echo(s,s->backspace);
            scf_tail(s,buf,left,*length,columns);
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
