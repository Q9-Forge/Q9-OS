#ifndef Q9_PATH_INFO_H
#define Q9_PATH_INFO_H
#include <stdint.h>
#include "q9scf_fields.h"
#define Q9A_PATH_NEXT 0U
#define Q9A_PATH_DETAIL 1U
#define Q9A_PATH_LOCAL 2U
/* One record per system path. DETAIL pages through its owners by PID. */
struct q9a_path_info {
    uint32_t system, mode, references, pid, locals;
    char device[33], program[32];
    uint8_t scf, echo, auto_lf, backspace, delete_line, uppercase, page, eor, eof;
    uint8_t data_dir, exec_dir;
    uint32_t column;
};
_Static_assert(sizeof(struct q9a_path_info)==100, "path report ABI");

static inline void q9_path_scf(struct q9a_path_info *out, const struct q9a_scf_path_options *o)
{
    out->scf = 1;
    out->echo = o->pd_echo;
    out->auto_lf = o->pd_alf;
    out->backspace = o->pd_backsp;
    out->delete_line = o->pd_delete;
    out->uppercase = o->pd_case;
    out->page = o->pd_page;
    out->eor = o->pd_eorch;
    out->eof = o->pd_eofch;
    out->column = o->pd_col;
}
#endif
