/* Interactive ReadLn adds ANSI key decoding, private recall and a Tab
 * completion request. The ordinary SCF editor performs the edits. */
#ifndef Q9_SCF_LINE_H
#define Q9_SCF_LINE_H
#include "../../../include/q9readln.h"

static inline void line_recall(struct scf_stream *s, struct q9_line *r, int up)
{
    unsigned pos = 0, old = r->length, n = 0;
    if ((!up && !r->recall) || (up && r->recall == 255)) return;
    unsigned target = up ? r->recall+1 : r->recall-1;
    for (unsigned i=0; i<target; ++i) {
        if (pos >= sizeof(r->history)) return;
        n = r->history[pos++];
        if (!n || n >= Q9_LINE_SIZE-1 || pos+n > sizeof(r->history)) return;
        pos += n;
    }
    if (!r->recall) copy(r->draft,r->text,old+1);
    if (!target) {
        while (n < Q9_LINE_SIZE-2 && r->draft[n]) ++n;
        copy(r->text,r->draft,n);
    } else copy(r->text,r->history+pos-n,n);
    while (r->cursor) { scf_echo(s,s->backspace); --r->cursor; }
    r->recall = target;
    r->text[n] = 0;
    r->cursor = r->length = n;
    scf_tail(s,(uint8_t *)r->text,0,n,n,old);
}

/* Decode ANSI navigation incrementally, including split input packets. */
static inline int line_key(struct q9_line *r, int c)
{
    unsigned prev = r->escape;
    r->escape = 0;
    if (!prev && c != 27) return c;
    if (c == 27) r->escape = 27;
    else if (prev == 27 && (c == '[' || c == 'O')) r->escape = '[';
    else if (prev == '[') {
        if (c >= '1' && c <= '6') r->escape = c;
        if (c == 'A') return 16;
        if (c == 'B') return 14;
        if (c == 'C') return 6;
        if (c == 'D') return 2;
        if (c == 'H') return 1;
        if (c == 'F') return 5;
    } else if (c == '~') {
        if (prev == '1') return 1;
        if (prev == '4') return 5;
        if (prev == '3') return 256;
    }
    return 0;
}

static inline int line_input(void *ctx, int (*next)(void *,enum scf_action *),
    struct scf_stream *s, uint8_t *skip, struct q9_line *r)
{
    if (r->length > Q9_LINE_SIZE-2 || r->cursor > r->length) return -Q9_ERR_PARAM;
    r->complete = 0;
    r->text[r->length] = 0;
    for (;;) {
        enum scf_action action = SCF_DATA;
        int c = next(ctx,&action);
        if (c < 0) return c;
        if (r->escape || (c == 27 && action != SCF_EOF)) {
            int key = line_key(r,c);
            if (!key) continue;
            if (key == 16 || key == 14) {
                line_recall(s,r,key == 16);
                continue;
            }
            switch (key) {
            case 1: action = SCF_HOME; break;
            case 5: action = SCF_LAST; break;
            case 2: action = SCF_LEFT; break;
            case 6: action = SCF_RIGHT; break;
            default: action = SCF_UNDER; break;
            }
        } else if (c == 9 && (action == SCF_TOGGLE || action == SCF_IGNORE || action == SCF_DATA)) {
            r->complete = 1;
            return r->length+1;
        } else if ((c == 16 && action == SCF_REPRINT) ||
                   ((c == 16 || c == 14) && (action == SCF_IGNORE || action == SCF_DATA))) {
            line_recall(s,r,c == 16);
            continue;
        } else if (action == SCF_EOF && r->length) {
            action = SCF_UNDER;
        } else if (action == SCF_DATA && (c < 32 || c >= 127)) {
            continue;
        }
        unsigned length = r->length, cursor = r->cursor;
        s->cursor = &cursor;
        enum scf_result result = scf_edit(s,c,action,skip,(uint8_t *)r->text,
            &length,Q9_LINE_SIZE-1,Q9_LINE_SIZE-1,1);
        s->cursor = 0;
        r->length = length;
        r->cursor = cursor;
        r->text[length] = 0;
        if (result == SCF_RECORD) return length;
        if (result == SCF_EMPTY_EOF) {
            if (s->echo) scf_cooked(s,s->eor);
            return -Q9_ERR_EOF;
        }
    }
}
#endif
