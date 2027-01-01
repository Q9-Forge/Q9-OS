/* Terminal policy shared by both SCF request ABIs. */
#ifndef Q9_SCF_TERMINAL_H
#define Q9_SCF_TERMINAL_H
#include "../../../include/q9char.h"
#include "../../../include/q9scf_options.h"
#include "stream.h"

static void copy(void *destination, const void *source, size_t count)
{ unsigned char *d = destination; const unsigned char *s = source; while (count--) *d++ = *s++; }

static inline void scf_open_options(struct q9a_scf_path_options *path,
    const struct q9a_scf_path_options *defaults, const struct q9a_scf_lu_options *unit)
{
    copy(path, defaults, sizeof(*path));
    path->pd_intr = unit->v_intr;
    path->pd_quit = unit->v_quit;
}

static inline int scf_set_options(struct q9a_scf_path_options *options,
    const struct q9a_scf_lu_options *unit, const void *buffer)
{
    struct q9a_scf_path_options candidate;
    copy(&candidate, buffer, sizeof(candidate));
    if (candidate.pd_eorch != options->pd_eorch) return -225; /* read-only EOR */
    /* Column/error fields are runtime state; caller snapshots cannot overwrite them. */
    candidate.pd_col = 0; candidate.pd_err = 0;
    if (!q9a_scf_options_valid(&candidate, unit)) return -225;
    if (candidate.pd_eofch) {
        const struct q9a_inmap *map = &candidate.pd_inmap[candidate.pd_eofch-1];
        if (map->type != Q9A_MAP_EDIT || map->func_code != Q9A_EDIT_ENDOFILE) return -225;
    }
    candidate.pd_col = options->pd_col; candidate.pd_err = options->pd_err;
    copy(options, &candidate, sizeof(candidate)); return 0;
}
static struct scf_stream scf_stream_for(struct q9a_scf_path_options *o, void *out,
    unsigned (*emit)(void *, uint8_t))
{
    return (struct scf_stream){
        .eor = o->pd_eorch, .upper = o->pd_case, .auto_lf = o->pd_alf, .nulls = o->pd_nulls,
        .tab = o->pd_tabch, .tab_size = o->pd_tabsiz,
        .echo = o->pd_echo && emit, .backspace = o->pd_bspch, .erase = o->pd_backsp,
        .erase_line = o->pd_delete, .bell = o->pd_bellch, .column = &o->pd_col, .insert = &o->pd_insm, .nav = o->pd_nav,
        .context = out, .emit = emit
    };
}
static enum scf_action mapped(const struct q9a_scf_path_options *o, unsigned c)
{
    if ((!c || c >= 32) && c != 127) return SCF_DATA;
    const struct q9a_inmap *map = &o->pd_inmap[c == 127 ? 31 : c - 1];
    if (map->type == Q9A_MAP_IGNORE) return SCF_IGNORE;
    if (map->type != Q9A_MAP_EDIT) return SCF_DATA;
    if (map->func_code == Q9A_EDIT_ENDOFILE) return o->pd_eofch ? SCF_EOF : SCF_IGNORE;
    return (enum scf_action)map->func_code;
}

/* Check keyboard signals before editing. Binary receivers disable both
 * signal characters on their path with SetStat before using Read. */
static inline int scf_character(const struct q9a_scf_path_options *o,
    int c, enum scf_action *action)
{
    if (c < 0) return c;
    if (c && c == o->pd_intr) return Q9A_IO_INTR;
    if (c && c == o->pd_quit) return Q9A_IO_QUIT;
    if (action) *action = mapped(o,c);
    return c;
}
static inline unsigned scf_signal(int result)
{
    return result == Q9A_IO_INTR ? Q9A_S_INT : result == Q9A_IO_QUIT ? Q9A_S_QUIT : 0;
}
#endif
