/* Line editing with UTF-8. A small terminal model must always show the edited line. */
#include "q9errno.h"
#include "../scf_common/terminal.h"
#include "../scf_common/line.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 300, ROUNDS = 200000, EOR = 13, BACKSPACE = 8, BELL = 7 };
struct screen { char cells[WIDTH][5]; unsigned at, used, bells; uint8_t part[4]; };
/* Like a real terminal: only whole characters print, anything else shows one symbol per byte. */
static unsigned show(void *ctx, uint8_t c)
{
    struct screen *t = ctx;
    if (t->used && q9_utf8_next(t->part[0], t->used, c)) t->part[t->used++] = c;
    else {
        for (unsigned i = 0; i < t->used; i++) snprintf(t->cells[t->at++], 5, "%c", t->part[i]);
        t->used = 0;
        if (c == BELL) { t->bells++; return 0; }
        if (c == BACKSPACE) { assert(t->at); t->at--; return 0; }
        t->part[t->used++] = c;
    }
    if (t->used == q9_utf8_need(t->part[0])) {
        assert(t->at < WIDTH);
        snprintf(t->cells[t->at++], 5, "%.*s", (int)t->used, (const char *)t->part);
        t->used = 0;
    }
    return 0;
}
/* Compare the screen, the cursor and blanks behind the line with the buffer. */
static void same(const struct screen *t, const uint8_t *line, unsigned length, unsigned cursor)
{
    unsigned column = 0;
    for (unsigned i = 0; i < length; column++) {
        unsigned n = q9_utf8_size(line + i, length - i);
        if (i == cursor) assert(t->at == column);
        assert(strlen(t->cells[column]) == n && !memcmp(t->cells[column], line + i, n));
        i += n;
    }
    if (cursor == length) assert(t->at == column);
    for (; column < WIDTH; column++) assert(!strcmp(t->cells[column], " "));
}
static void clear_screen(struct screen *t)
{
    memset(t, 0, sizeof *t);
    for (unsigned i = 0; i < WIDTH; i++) strcpy(t->cells[i], " ");
}
static uint32_t seed = 0x51395554;
static unsigned pick(unsigned n)
{
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 8) % n;
}
static const char *const letters[] = {"a", "z", " ", "\303\244", "\303\237", "\342\202\254", "\360\237\230\200"};

static void random_edits(void)
{
    static const enum scf_action moves[] = {SCF_LEFT, SCF_LEFT, SCF_RIGHT, SCF_HOME, SCF_LAST, SCF_BACK, SCF_BACK,
        SCF_UNDER, SCF_WORD_LEFT, SCF_WORD_RIGHT, SCF_TRUNCATE, SCF_DELETE, SCF_TOGGLE, SCF_IGNORE};
    static struct screen t;
    uint8_t line[24], skip = 0, insert = 255;
    unsigned length = 0, cursor = 0;
    uint32_t column = 0;
    struct scf_stream s = {.eor = EOR, .echo = 1, .backspace = BACKSPACE, .erase = 1, .erase_line = 1, .bell = BELL,
                           .column = &column, .cursor = &cursor, .insert = &insert, .context = &t, .emit = show};
    clear_screen(&t);
    for (unsigned round = 0; round < ROUNDS; round++) {
        if (pick(3)) {
            const char *c = letters[pick(sizeof letters / sizeof *letters)];
            unsigned before = t.bells, old = length;
            for (; *c; c++)
                assert(scf_edit(&s, (uint8_t)*c, SCF_DATA, &skip, line, &length, sizeof line, 99, 1) == SCF_MORE);
            assert(t.bells == before || (t.bells == before + 1 && length == old));
        } else {
            enum scf_action move = moves[pick(sizeof moves / sizeof *moves)];
            if (move == SCF_DELETE && pick(8)) continue;
            assert(scf_edit(&s, 1, move, &skip, line, &length, sizeof line, 99, 1) == SCF_MORE);
        }
        assert(!skip && length < sizeof line && !t.used);
        same(&t, line, length, cursor);
    }
    assert(t.bells > 100);
}
static void broken_input(void)
{
    static struct screen t;
    uint8_t line[16], skip = 0;
    unsigned length = 0, cursor = 0;
    struct scf_stream s = {.eor = EOR, .echo = 1, .backspace = BACKSPACE, .erase = 1, .bell = BELL,
                           .cursor = &cursor, .context = &t, .emit = show};
#define key(c, action) scf_edit(&s, c, action, &skip, line, &length, sizeof line, 99, 1)
    clear_screen(&t);
    /* Half a character shows nothing. The next key turns it into a symbol of its own. */
    key('x', SCF_DATA); key(1, SCF_LEFT); key(0xc3, SCF_DATA);
    assert(t.at == 0 && !t.used && !strcmp(t.cells[0], "x"));
    key('b', SCF_DATA);
    assert(length == 3 && !memcmp(line, "\303bx", 3) && t.at == 2 && !strcmp(t.cells[1], "b"));
    key(8, SCF_BACK); key(8, SCF_BACK);
    assert(length == 1 && line[0] == 'x');
    /* A stale state from an abandoned line has no effect. */
    skip = SCF_HELD | 2; length = cursor = 0;
    key(0xa4, SCF_DATA);
    assert(length == 1 && !skip);
    /* The record ends a half character, and the LF of a CR LF pair is dropped. */
    length = cursor = 0; key(0xe2, SCF_DATA); key(0x82, SCF_DATA);
    assert(key(13, SCF_END) == SCF_RECORD && length == 3 && skip == SCF_SKIP_LF);
    length = cursor = 0;
    assert(key(10, SCF_END) == SCF_MORE && !length && !skip);
#undef key
    /* A short read request ends in the middle and shows what it has. */
    s.cursor = 0; length = 0;
    assert(scf_edit(&s, 0xc3, SCF_DATA, &skip, line, &length, 1, 1, 0) == SCF_RECORD && !skip && length == 1);
}
static int next(void *ctx, enum scf_action *action)
{
    const int **input = ctx;
    int c = *(*input)++;
    if (c == EOR) *action = SCF_END;
    if (c == BACKSPACE) *action = SCF_BACK;
    return c;
}
static void preset_line(void)
{
    static struct screen t;
    struct q9a_scf_path_options options = {.pd_eorch = EOR, .pd_insm = 255, .pd_echo = 1, .pd_bspch = BACKSPACE, .pd_backsp = 1};
    struct scf_stream stream = scf_stream_for(&options, &t, show);
    struct q9_scf_preset r = {.breaks = 1U << 9, .text = "gr\303\274n", .length = 5, .cursor = 5};
    uint8_t escape = 0, skip = 0;
    int more;
    clear_screen(&t);
    for (unsigned i = 0; i < r.length; i++) show(&t, (uint8_t)r.text[i]);
    assert(valid_preset(&r));
    /* Left twice, Backspace, Alt with an umlaut, half an umlaut and Tab. */
    const int keys[] = {27, '[', 'D', 27, '[', 'D', 27, '[', 'C', BACKSPACE, 27, 0xc3, 0xb6, 0xc3, 9, EOR};
    const int *p = keys;
    int n = line_input(&p, next, &stream, &skip, &r, &escape, &more);
    assert(n == 7 && more && !skip && !memcmp(r.text, "gr\303\266\303\tn", 7));
    assert(t.at == 4 && !strcmp(t.cells[2], "\303\266") && !strcmp(t.cells[4], "n"));
    r.text[0] = 127;
    assert(!valid_preset(&r));
}
int main(void)
{
    random_edits();
    broken_input();
    preset_line();
    printf("PASS UTF-8 line editing, %u random edits match a terminal model\n", ROUNDS);
    return 0;
}
