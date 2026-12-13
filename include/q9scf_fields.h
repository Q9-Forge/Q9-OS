/* SCF fields shared by the native ABI and the tool-side parameter block
 * adapters. Only the native ABI passes this layout directly to the kernel. */
#ifndef Q9_SCF_FIELDS_H
#define Q9_SCF_FIELDS_H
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
#endif
