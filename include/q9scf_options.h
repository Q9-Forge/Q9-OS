/* SCF option layout and validation shared across all four targets. */
#ifndef Q9A_SCF_OPTIONS_H
#define Q9A_SCF_OPTIONS_H
#include "q9scf_fields.h"
_Static_assert(sizeof(struct q9a_scf_path_options) == 560, "Q9 LP64 path options");
_Static_assert(offsetof(struct q9a_scf_path_options, pd_inmap) == 8, "mapping alignment");
_Static_assert(offsetof(struct q9a_scf_path_options, pd_eorch) == 520, "path option layout");
_Static_assert(sizeof(struct q9a_scf_lu_options) == 26, "logical unit options");
static inline int q9a_scf_options_valid(const struct q9a_scf_path_options *p, const struct q9a_scf_lu_options *u)
{
    if (p->pd_optsize != sizeof(*p) || p->pd_extra || p->pd_time || p->pd_deventry ||
        p->pd_pause || p->pd_tabch > 31 || (p->pd_tabch && p->pd_tabch == p->pd_eorch) || p->pd_err || p->pd_col ||
        p->pd_intr > 31 || p->pd_quit > 31 || (p->pd_intr && p->pd_intr == p->pd_quit) || !p->pd_eorch || p->pd_eorch > 31 ||
        p->pd_eofch > 31 || u->v_optsize != sizeof(*u) || u->v_class || u->v_err ||
        u->v_pause || u->v_line || u->v_intr > 31 || u->v_quit > 31 ||
        (u->v_intr && u->v_intr == u->v_quit) || u->v_psch || u->v_xon ||
        u->v_xoff || u->v_baud || u->v_parity || u->v_stopbits != 1 || u->v_wordsize != 8 ||
        u->v_rtsstate || u->v_dcdstate) return 0;
    for (unsigned i = 0; i < Q9_NAV_COUNT; ++i)
        if (q9_nav_action(p->pd_nav,i) == 11) return 0;
    for (unsigned int i = 0; i < 9; i++) if (u->v_reserved[i]) return 0;
    for (unsigned int i = 0; i < 32; i++) {
        const struct q9a_inmap *m = &p->pd_inmap[i];
        if (m->size || m->string || m->type > Q9A_MAP_EDIT ||
            (m->type != Q9A_MAP_EDIT && m->func_code) ||
            (m->type == Q9A_MAP_EDIT && m->func_code > Q9A_EDIT_DELINE &&
             m->func_code != Q9A_EDIT_INSRTMODE && m->func_code != Q9A_EDIT_ENDOREC &&
             m->func_code != Q9A_EDIT_ENDOFILE)) return 0;
    }
    return p->pd_inmap[p->pd_eorch-1].type == Q9A_MAP_EDIT &&
           p->pd_inmap[p->pd_eorch-1].func_code == Q9A_EDIT_ENDOREC;
}
#endif
