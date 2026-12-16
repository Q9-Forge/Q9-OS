//-------------------------------------------------------------------------------------------------
// File:         q9wm.h
//
// Description:  Shared definitions of the window file manager q9wm (68k): memory access, call
//               context, path descriptor layout, codes, the assembler adapters of
//               q9wm_68k_entry.a and the interfaces between q9wm.c, q9wm_kbd.c and q9wm_gs.c.
//               Behaviour and offsets: docs/spec.md.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-15| 0.10| Initial version                                                          | cla
// 26-12-17| 0.11| Keyboard path from q9kbd (QSS_KbdPath, QSS_KeyIn, Q$Dup) instead of a    | cla
//         |     | nested Q$Open; QSS_KbdRun removed                                        |
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9WM_H
#define Q9WM_H

#include <stdint.h>

// Memory access at a 32-bit address. No outer parentheses: QCC rejects a parenthesised
// assignment target.
#define B(a) *(uint8_t *)(a)
#define W(a) *(uint16_t *)(a)
#define L(a) *(uint32_t *)(a)

// Error codes (spec section 12)
#define Q9_ERR_BMODE        0x00CB      // bad mode
#define Q9_ERR_BPNUM        0x00C9      // bad path number
#define Q9_ERR_UNKSVC       0x00D0      // unknown service or status code
#define Q9_ERR_EOF          0x00D3      // end of file
#define Q9_ERR_BPNAM        0x00D7      // bad path name
#define Q9_ERR_BNAM         0x00EB      // bad name
#define Q9_ERR_NOTRDY       0x00F6      // not ready
#define Q9_ERR_DEVBSY       0x00FA      // device busy
#define Q9_ERR_BM_EXISTS    0x4100      // a bitmap of that name exists
#define Q9_ERR_BM_NOTFOUND  0x4102      // bitmap not found

// Signals
#define Q9_SIG_WAKE         1           // wake up, never stored as pending
#define Q9_SIG_ABORT        2           // keyboard abort (quit character)
#define Q9_SIG_INTRPT       3           // keyboard interrupt

// Register frame of the caller (cD0 .. cA0 in the spec)
#define R_D0                0
#define R_D1                4
#define R_D2                8
#define R_D3                12
#define R_A0                32
#define R_LOW_WORD          2           // low word of a long register
#define R_LOW_BYTE          3           // low byte of a long register

// Process descriptor
#define P_ID                0           // process id
#define P_PID               2           // parent process id
#define P_SIGNAL            0x26        // pending signal
#define P_PATH              0x168       // path table: 32 words, system path numbers
#define P_PATH_BYTES        64          // size of the path table
#define P_PATH_MASK         0x7FFF      // path table entry without its flag bit
#define P_NPATHS            32          // entries of the path table

// Device table entry
#define V_DRIV              0           // driver module
#define V_STAT              4           // static storage

// Module header
#define M_EXEC              0x30        // offset of the entry table

// Driver entry slots (byte offset into the entry table)
#define D_READ              2
#define D_WRITE             4
#define D_GETSTAT           6
#define D_SETSTAT           8

// Path descriptor: header
#define PD_PD               0x00        // system path number
#define PD_MOD              0x02        // access mode
#define PD_DEV              0x04        // device table entry
#define PD_CPR              0x08        // process using the path
#define PD_BUF              0x0E        // path buffer (PATH_BUF bytes)
#define PD_USER             0x12        // group (word) and user (word) of the owner
#define PD_COUNT            0x1A        // number of users
// Path descriptor: work area shared with scf (spec 6.1)
#define PD_DV2              0x2A        // echo device table entry (q9wm attaches none)
#define PD_MAX              0x2E        // ReadLn: length of the previous line
#define PD_RAWF             0x30        // 1 = Read/Write, 0 = ReadLn/WritLn
// Path descriptor: q9wm part (spec 6.1)
#define PD_BMIX             0x44        // bitmap index, BMIX_NONE = none
#define PD_BM               0x46        // bitmap block, 0 = none; read by the graphics driver
#define PD_DIRIX            0x4A        // directory path: next bitmap index
#define PD_ATTR             0x4C        // attributes of the bitmap (word)
#define PD_OWNER            0x4E        // owner of the bitmap (word)
#define PD_DATE             0x50        // creation date and time: yy mm dd hh mm ss
#define PD_SIZE             0x56        // size of the bitmap in bytes
#define PD_FIELDS_END       0x5A        // end of the q9wm part
// Path descriptor: options
#define PD_OPT              0x80        // start of the options
#define PD_UPC              0x81        // upper case only
#define PD_BSO              0x82        // backspace: blank and backspace again
#define PD_DLO              0x83        // delete line: new line instead of backspaces
#define PD_EKO              0x84        // echo
#define PD_ALF              0x85        // line feed after carriage return
#define PD_NUL              0x86        // nulls after a line end
#define PD_PAU              0x87        // page pause
#define PD_PAG              0x88        // lines per page
#define PD_BSP              0x89        // backspace character
#define PD_DEL              0x8A        // delete line character
#define PD_EOR              0x8B        // end of record character
#define PD_EOF              0x8C        // end of file character
#define PD_RPR              0x8D        // reprint line character
#define PD_DUP              0x8E        // duplicate previous line character
#define PD_PSC              0x8F        // pause character
#define PD_INT              0x90        // interrupt character
#define PD_QUT              0x91        // quit character
#define PD_BSE              0x92        // backspace echo character
#define PD_OVF              0x93        // line overflow character
#define PD_XON              0x98        // X-ON character
#define PD_XOFF             0x99        // X-OFF character
#define PD_TAB              0x9A        // tab character
#define PD_TABS             0x9B        // tab width
#define PD_TBL              0x9C        // device table entry (copy for name lookups)
#define PD_COL              0xA0        // current output column (word)

// Option offsets relative to PD_OPT, for the option block of the keyboard path
#define OPT_UPC             (PD_UPC - PD_OPT)
#define OPT_EKO             (PD_EKO - PD_OPT)
#define OPT_ALF             (PD_ALF - PD_OPT)
#define OPT_NUL             (PD_NUL - PD_OPT)
#define OPT_PAU             (PD_PAU - PD_OPT)
#define OPT_PSC             (PD_PSC - PD_OPT)
#define OPT_INT             (PD_INT - PD_OPT)
#define OPT_QUT             (PD_QUT - PD_OPT)
#define OPT_XON             (PD_XON - PD_OPT)
#define OPT_XOFF            (PD_XOFF - PD_OPT)
#define OPT_BLOCK           128         // size of the option block of a path

#define OPT_COPY            28          // option bytes QSS_Opt copies from the caller
#define PATH_BUF            256         // path buffer and maximum line
#define BMIX_NONE           0xFFFF      // PD_BMIX: no bitmap
#define MODE_DIR            0x80        // PD_MOD: directory access
#define MODE_RW             3           // PD_MOD: read and write bits
#define MODE_UPDATE         3           // Q$Open: read and write
#define CHAR_CR             13          // carriage return
#define CHAR_LF             10          // line feed
#define CHAR_SPACE          32          // blank; codes below are control characters
#define CHAR_CTL_ECHO       '.'         // echo of a control character
#define CASE_DIFF           32          // distance between lower and upper case letters

// Status codes (spec sections 7 and 8)
#define SS_OPT              0x00        // path options
#define SS_READY            0x01        // input ready
#define SS_FD               0x0F        // file descriptor
#define SS_SSIG             0x1A        // signal on input
#define SS_RELEA            0x1B        // release SS_SSIG
#define SS_FDINF            0x20        // file descriptor by index
#define SS_OPEN             0x2A        // path opened (to the driver)
#define SS_CLOSE            0x2B        // path closed (to the driver)
#define SS_CRBM             0x100       // create a bitmap
#define SS_SETKEY           0x10A       // attach a keyboard device
#define SS_AUXKBD           0x220       // auxiliary keyboard mode
#define SS_AUXREAD          0x221       // read from the auxiliary buffer
#define SS_AUXRDY           0x222       // characters in the auxiliary buffer
#define SS_AUXSSIG          0x223       // signal on auxiliary input
#define SS_AUXPUT           0x224       // put a character back
#define SS_KBDPATH          0x226       // attach the keyboard path of the caller (q9kbd)
#define SS_KEYIN            0x227       // one key from the keyboard reader (q9kbd)
#define SS_KBDLNK           1234        // keyboard link to the keyboard driver

// Directory entry and file descriptor (spec 4.3, 7.1)
#define DIR_NAME_MAX        28          // name field, also the longest bitmap name
#define DIR_FDADDR          28          // index in the bitmap table
#define DIR_SIZE            32          // size of an entry
#define DIR_LAST_BIT        0x80        // marks the last character of the name
#define FD_ATT              0           // attributes (low byte)
#define FD_OWN              1           // owner (word)
#define FD_DAT              3           // date yy mm dd hh mm
#define FD_DAT_LEN          5
#define FD_LNK              8           // link count
#define FD_SIZ              9           // size (long)
#define FD_CREAT            13          // creation date yy mm dd
#define FD_CREAT_LEN        3
#define FD_SIZE             16          // size of the descriptor
#define FD_LINKS            1           // link count q9wm reports
#define DATE_LEN            6           // yy mm dd hh mm ss
#define CRBM_PAR_NAME       6           // QSS_CrBm parameter block: pointer to the name (spec 6.6)

// File manager entry numbers (order of the entry table)
#define OP_CREATE           0
#define OP_OPEN             1
#define OP_MAKDIR           2
#define OP_CHGDIR           3
#define OP_DELETE           4
#define OP_SEEK             5
#define OP_READ             6
#define OP_WRITE            7
#define OP_READLN           8
#define OP_WRITLN           9
#define OP_GETSTAT          10
#define OP_SETSTAT          11
#define OP_CLOSE            12

// Kernel register block of the q9wm_k_* adapters: D0, D1, D2, D3, A0, A1, A2
#define K_D0                0
#define K_D1                1
#define K_D2                2
#define K_D3                3
#define K_A0                4
#define K_A1                5
#define K_A2                6
#define K_REGS              7

// Result of a driver call: bit 31 set on error, the error code in the low word
#define DRV_ERR_FLAG        0x80000000
#define DRV_ERR_MASK        0xFFFF

struct wm_ctx {
    uint32_t pd;        // path descriptor
    uint32_t proc;      // process descriptor of the caller
    uint32_t regs;      // register frame of the caller
    uint32_t glob;      // system globals
};

// q9wm_68k_entry.a. No "extern": that would select another calling convention that needs a
// non-re-entrant scratch area.
int32_t q9wm_drvcall(uint32_t routine, uint32_t pd, uint32_t stat, int32_t arg,
                     uint32_t proc, uint32_t regs, uint32_t glob);
int32_t q9wm_k_prsnam(uint32_t *r);
int32_t q9wm_k_srqmem(uint32_t *r);
int32_t q9wm_k_srtmem(uint32_t *r);
int32_t q9wm_k_ioqu(uint32_t *r);
int32_t q9wm_k_gprocp(uint32_t *r);
int32_t q9wm_k_send(uint32_t *r);
int32_t q9wm_k_sleep(uint32_t *r);
int32_t q9wm_k_time(uint32_t *r);
int32_t q9wm_k_open(uint32_t *r);
int32_t q9wm_k_close(uint32_t *r);
int32_t q9wm_k_dup(uint32_t *r);
int32_t q9wm_k_read(uint32_t *r);
int32_t q9wm_k_write(uint32_t *r);
int32_t q9wm_k_getstt(uint32_t *r);
int32_t q9wm_k_setstt(uint32_t *r);
uint32_t q9wm_irq_mask(uint32_t sr);
void q9wm_irq_restore(uint32_t sr);

// q9wm.c: services for q9wm_kbd.c
void wm_send(uint32_t pid, uint32_t sig);
int32_t wm_sleep(struct wm_ctx *c);
int32_t wm_has_path(uint32_t proc, uint32_t pdnum);

// q9wm_kbd.c
int32_t kbd_setkey(struct wm_ctx *c, uint32_t stat);
int32_t kbd_path(struct wm_ctx *c, uint32_t stat);
int32_t kbd_keyin(struct wm_ctx *c, uint32_t stat);
int32_t kbd_aux(struct wm_ctx *c, uint32_t stat, uint32_t code);
int32_t kbd_conout(struct wm_ctx *c, uint32_t stat, uint32_t ch);

// q9wm_gs.c: layout of the device static storage and the bitmap blocks (spec 6.2 - 6.5). A
// "target" is a bitmap block or the device static storage; both start with the terminal part.
#define GS_NBITMAP          32          // entries of the bitmap table
#define GS_NOPATH           0xFFFF      // no keyboard path
#define GS_FOCUS_FIXED      0xFFFF      // focus mode word: focus always on
#define GS_FOCUS_OFF        0x0000      // focus mode word: switch character toggles, off
#define GS_FOCUS_ON         0x00FF      // focus mode word: switch character toggles, on

uint32_t gs_busy(uint32_t t);
void gs_claim(uint32_t t, uint32_t pid, uint32_t pd);
void gs_set_busy(uint32_t t, uint32_t pid);
uint32_t gs_owner(uint32_t t);
void gs_set_owner(uint32_t t, uint32_t pid);
void gs_set_chars(uint32_t t, uint32_t pd);
void gs_clear_wake(uint32_t t);
void gs_set_wake(uint32_t t, uint32_t pid);
void gs_set_line(uint32_t t, uint32_t n);
uint32_t gs_count_line(uint32_t t);
uint32_t gs_pause(uint32_t t);
void gs_set_pause(uint32_t t, uint32_t ch);
uint32_t gs_xoff(uint32_t t);
void gs_set_xoff(uint32_t t, uint32_t on);
uint32_t gs_special(uint32_t t, uint32_t ch);
int32_t gs_input_put(uint32_t t, uint32_t ch);
uint32_t gs_take_ssig(uint32_t t, uint32_t *sig);
uint32_t gs_take_wake(uint32_t t);

uint32_t gs_bitmap(uint32_t stat, uint32_t ix);
uint32_t gs_kbd_path(uint32_t stat);
void gs_set_kbd_path(uint32_t stat, uint32_t path);
uint32_t gs_reader(uint32_t stat);
void gs_set_reader(uint32_t stat, uint32_t proc);
void gs_set_switch(uint32_t stat, uint32_t ch);
uint32_t gs_switch(uint32_t stat);
void gs_set_focus_mode(uint32_t stat, uint32_t mode);
uint32_t gs_focus_fixed(uint32_t stat);
uint32_t gs_focus_on(uint32_t stat);
void gs_toggle_focus(uint32_t stat);
uint32_t gs_focus(uint32_t stat);
uint32_t gs_focus_addr(uint32_t stat);
void gs_set_fkeys(uint32_t stat, uint32_t table);
int32_t gs_display_key(uint32_t stat);
uint32_t gs_irq_sr(uint32_t stat);
uint32_t gs_aux_mode(uint32_t stat);
void gs_set_aux_mode(uint32_t stat, uint32_t mode);
uint32_t gs_aux_count(uint32_t stat);
uint32_t gs_aux_get(uint32_t stat);
int32_t gs_aux_put(uint32_t stat, uint32_t ch);
uint32_t gs_take_aux_sig(uint32_t stat, uint32_t *sig);
void gs_set_aux_sig(uint32_t stat, uint32_t pid, uint32_t sig);

uint32_t gs_bm_name(uint32_t bm);
uint32_t gs_bm_cols(uint32_t bm);
uint32_t gs_bm_rows(uint32_t bm);
uint32_t gs_bm_bpp(uint32_t bm);
uint32_t gs_bm_attr(uint32_t bm);
void gs_set_bm_attr(uint32_t bm, uint32_t attr);
uint32_t gs_bm_owner(uint32_t bm);
void gs_set_bm_owner(uint32_t bm, uint32_t owner);
uint32_t gs_bm_date(uint32_t bm);

#endif
