/* Portable OS-9 SCF field organization, native Q9 AArch64 layout.
 * This defines our LP64 ABI, not an official Microware ARM64 ABI.
 * Mapping type numbers below are Q9 profile assignments pending SDK verification. */
#ifndef Q9A_SCF_OPTIONS_H
#define Q9A_SCF_OPTIONS_H
#include <stdint.h>
#include <stddef.h>
#define Q9A_MAP_IGNORE 0U
#define Q9A_MAP_PASS 1U
#define Q9A_MAP_EDIT 2U
#define Q9A_EDIT_DELCHRL 6U
#define Q9A_EDIT_DELINE 10U
#define Q9A_EDIT_ENDOREC 14U
#define Q9A_EDIT_ENDOFILE 15U
struct q9a_inmap { uint16_t type, func_code; uint32_t size; uint64_t string; };
struct q9a_scf_path_options {
    uint16_t pd_optsize, pd_extra;
    struct q9a_inmap pd_inmap[32];
    uint8_t pd_eorch, pd_eofch, pd_tabch, pd_bellch, pd_bspch;
    uint8_t pd_case, pd_backsp, pd_delete, pd_echo, pd_alf, pd_pause, pd_insm;
    uint8_t pd_nulls, pd_page, pd_tabsiz, pd_err, pd_rsvd[2];
    uint32_t pd_col, pd_time;
    uint64_t pd_deventry;
};
struct q9a_scf_lu_options {
    uint16_t v_optsize;
    uint8_t v_class, v_err, v_pause, v_line, v_intr, v_quit, v_psch;
    uint8_t v_xon, v_xoff, v_baud, v_parity, v_stopbits, v_wordsize;
    uint8_t v_rtsstate, v_dcdstate, v_reserved[9];
};
_Static_assert(sizeof(struct q9a_scf_path_options) == 560, "Q9 LP64 path options");
_Static_assert(offsetof(struct q9a_scf_path_options, pd_inmap) == 8, "mapping alignment");
_Static_assert(offsetof(struct q9a_scf_path_options, pd_eorch) == 520, "path option layout");
_Static_assert(sizeof(struct q9a_scf_lu_options) == 26, "logical unit options");
static inline int q9a_scf_options_valid(const struct q9a_scf_path_options *p, const struct q9a_scf_lu_options *u)
{
    if (p->pd_optsize != sizeof(*p) || p->pd_extra || p->pd_time || p->pd_deventry ||
        p->pd_pause || p->pd_insm || p->pd_tabch || p->pd_tabsiz || p->pd_err || p->pd_col ||
        p->pd_rsvd[0] || p->pd_rsvd[1] || !p->pd_eorch || p->pd_eorch > 31 ||
        p->pd_eofch > 31 || u->v_optsize != sizeof(*u) || u->v_class || u->v_err ||
        u->v_pause || u->v_line || u->v_intr > 31 || u->v_quit > 31 ||
        (u->v_intr && u->v_intr == u->v_quit) || u->v_psch || u->v_xon ||
        u->v_xoff || u->v_baud || u->v_parity || u->v_stopbits != 1 || u->v_wordsize != 8 ||
        u->v_rtsstate || u->v_dcdstate) return 0;
    for (unsigned int i = 0; i < 9; i++) if (u->v_reserved[i]) return 0;
    for (unsigned int i = 0; i < 32; i++) {
        const struct q9a_inmap *m = &p->pd_inmap[i];
        if (m->size || m->string || m->type > Q9A_MAP_EDIT ||
            (m->type != Q9A_MAP_EDIT && m->func_code) ||
            (m->type == Q9A_MAP_EDIT && m->func_code != Q9A_EDIT_DELCHRL &&
             m->func_code != Q9A_EDIT_DELINE && m->func_code != Q9A_EDIT_ENDOREC && m->func_code != Q9A_EDIT_ENDOFILE)) return 0;
    }
    return p->pd_inmap[p->pd_eorch-1].type == Q9A_MAP_EDIT &&
           p->pd_inmap[p->pd_eorch-1].func_code == Q9A_EDIT_ENDOREC;
}
#endif
