/* Fixed-width SCF path and logical unit option records for both request ABIs. */
#ifndef Q9_SCF_FIELDS_H
#define Q9_SCF_FIELDS_H
#include <stdint.h>
#include <stddef.h>
#define Q9A_MAP_IGNORE 0U
#define Q9A_MAP_PASS 1U
#define Q9A_MAP_EDIT 2U
/* OS-9 SCF control-character mapping table. 11 and 13 are reserved.
 * Use the tmode spelling for public names. */
#define Q9A_EDIT_MOVELEFT 0U
#define Q9A_EDIT_MOVERIGHT 1U
#define Q9A_EDIT_MOVEBEG 2U
#define Q9A_EDIT_MOVEEND 3U
#define Q9A_EDIT_REPRINT 4U
#define Q9A_EDIT_TRUNCATE 5U
#define Q9A_EDIT_DELCHRL 6U
#define Q9A_EDIT_DELCHRU 7U
#define Q9A_EDIT_DELWRDL 8U
#define Q9A_EDIT_DELWRDR 9U
#define Q9A_EDIT_DELINE 10U
#define Q9A_EDIT_INSRTMODE 12U
#define Q9A_EDIT_ENDOREC 14U
#define Q9A_EDIT_ENDOFILE 15U
struct q9a_inmap { uint16_t type, func_code; uint32_t size; uint64_t string; };
struct q9a_scf_path_options {
    uint16_t pd_optsize, pd_extra;
    /* Former alignment gap. Two key overrides per byte, zero selects defaults. */
    uint8_t pd_nav[4];
    _Alignas(8) struct q9a_inmap pd_inmap[32];
    uint8_t pd_eorch, pd_eofch, pd_tabch, pd_bellch, pd_bspch;
    uint8_t pd_case, pd_backsp, pd_delete, pd_echo, pd_alf, pd_pause, pd_insm;
    uint8_t pd_nulls, pd_page, pd_tabsiz, pd_err, pd_intr, pd_quit;
    uint32_t pd_col, pd_time;
    _Alignas(8) uint64_t pd_deventry;
};
enum q9_nav_key { Q9_LEFT, Q9_RIGHT, Q9_HOME, Q9_END, Q9_INSERT, Q9_DELETE, Q9_UP, Q9_DOWN, Q9_NAV_COUNT };
#define Q9_NAV_PREV 13U
#define Q9_NAV_NEXT 14U
static inline unsigned q9_nav_action(const uint8_t *nav, unsigned key)
{
    static const uint8_t defaults[Q9_NAV_COUNT] = {
        Q9A_EDIT_MOVELEFT, Q9A_EDIT_MOVERIGHT, Q9A_EDIT_MOVEBEG, Q9A_EDIT_MOVEEND,
        Q9A_EDIT_INSRTMODE, Q9A_EDIT_DELCHRU, Q9_NAV_PREV, Q9_NAV_NEXT
    };
    unsigned v = nav ? (nav[key/2] >> (4*(key%2))) & 15 : 0;
    return v ? v-1 : defaults[key];
}
struct q9a_scf_lu_options {
    uint16_t v_optsize;
    uint8_t v_class, v_err, v_pause, v_line, v_intr, v_quit, v_psch;
    uint8_t v_xon, v_xoff, v_baud, v_parity, v_stopbits, v_wordsize;
    uint8_t v_rtsstate, v_dcdstate, v_reserved[9];
};
#endif
