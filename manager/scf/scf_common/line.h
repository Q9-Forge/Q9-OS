#ifndef Q9_SCF_LINE_H
#define Q9_SCF_LINE_H
#include "../../../include/q9io_abi.h"

static inline int valid_preset(const struct q9_scf_preset *r)
{
    if (!r || r->length > 254 || r->cursor > r->length ||
        (r->breaks & ~((1U<<9)|(1U<<14)|(1U<<16)))) return 0;
    for (unsigned i=0; i<r->length; ++i)
        if ((unsigned char)r->text[i]<32 || r->text[i]==127) return 0;
    return 1;
}

/* Decode ANSI navigation incrementally, including split input packets. */
static inline int line_key(uint8_t *escape, int c)
{
    unsigned prev = *escape;
    *escape = 0;
    /* Return key index plus one. Consume unsupported CSI parameters so
     * Page Up, Page Down and modified arrows never insert literal tails. */
    if (c == 27) *escape = 27;
    else if (prev == 27 && (c == '[' || c == 'O')) *escape = '[';
    else if (prev == '[') {
        if (c >= '0' && c <= '9') *escape = c;
        else if (c == 'A') return Q9_UP+1;
        else if (c == 'B') return Q9_DOWN+1;
        else if (c == 'C') return Q9_RIGHT+1;
        else if (c == 'D') return Q9_LEFT+1;
        else if (c == 'H') return Q9_HOME+1;
        else if (c == 'F') return Q9_END+1;
        else if (c >= 32 && c < 64) *escape = '?';
    } else if (c == '~') {
        if (prev == '1' || prev == '7') return Q9_HOME+1;
        if (prev == '4' || prev == '8') return Q9_END+1;
        if (prev == '2') return Q9_INSERT+1;
        if (prev == '3') return Q9_DELETE+1;
    } else if (prev != 27 && c >= 32 && c < 64) *escape = '?';
    return 0;
}

static inline int line_input(void *ctx, int (*next)(void *,enum scf_action *),
    struct scf_stream *s, uint8_t *skip, struct q9_scf_preset *r, uint8_t *escape, int *more)
{
    if (r->length > sizeof(r->text)-2 || r->cursor > r->length) return -Q9_ERR_PARAM;
    *more = 0;
    r->text[r->length] = 0;
    for (;;) {
        enum scf_action action = SCF_DATA;
        int c = next(ctx,&action);
        if (c < 0) return c;
        if (c >= 0x80) *escape = 0; /* Alt with a letter outside ASCII types the letter. */
        if (*escape || (c == 27 && action != SCF_EOF)) {
            int key = line_key(escape,c);
            if (!key) continue;
            unsigned op = q9_nav_action(s->nav,key-1);
            if (op == Q9_NAV_PREV || op == Q9_NAV_NEXT) {
                c = op == Q9_NAV_PREV ? 16 : 14;
                action = SCF_IGNORE;
            } else {
                c = 0;
                action = (enum scf_action)op;
            }
        }
        if (c < 32 && (r->breaks & (1U<<c)) &&
            (action == SCF_IGNORE || action == SCF_DATA ||
             (c == 9 && action == SCF_TOGGLE) || (c == 16 && action == SCF_REPRINT))) {
            /* Short record, with the requested key at the insertion point. */
            scf_show(s,(uint8_t *)r->text,scf_held(*skip,(uint8_t *)r->text,r->cursor),r->cursor,r->length);
            *skip = 0;
            for (unsigned i=r->length; i>r->cursor; --i) r->text[i]=r->text[i-1];
            r->text[r->cursor]=c;
            *more = 1;
            return r->length+1;
        } else if (action == SCF_EOF && r->length) {
            action = SCF_UNDER;
        } else if (action == SCF_DATA && (c < 32 || c == 127)) {
            continue;
        }
        unsigned length = r->length, cursor = r->cursor;
        s->cursor = &cursor;
        enum scf_result result = scf_edit(s,c,action,skip,(uint8_t *)r->text,
            &length,sizeof(r->text)-1,sizeof(r->text)-1,1);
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
