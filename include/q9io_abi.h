/* Shared file and display operations, options and fixed-width snapshots. */
#ifndef Q9_IO_ABI_H
#define Q9_IO_ABI_H
#include <stdint.h>
/* Sized, directional status payloads for native file managers. */
#define Q9A_SS_BUFFERED(code) ((code)>=0x7300U && (code)<=0x73ffU)
/* SCF input preset. Text is copied into the terminal, never borrowed.
 * A selected control key returns the text with that key at the cursor.
 * The caller can then replace the draft before continuing ReadLn. */
#define Q9A_SS_PRELOAD 0x7325U
struct q9_scf_preset {
    uint32_t breaks;
    uint8_t length, cursor;
    char text[256];
};
#define Q9A_SS_SPACE 0x7320U
/* Keyboard layout of the primary console. Set: struct q9_keymap (q9keymap.h), or
 * Q9_KEYMAP_NAME bytes naming a built-in layout ("us").
 * Get: the layout name, Q9_KEYMAP_NAME bytes, NUL padded. */
#define Q9A_SS_KEYMAP 0x7330U
#define Q9A_SS_SPACE_STEP 0x7324U /* Advance one bounded batch. Retry EAGAIN. */
#define Q9A_SS_SPACE_CACHED 0x7323U /* Same result, EAGAIN if a scan is needed. */
struct q9_volume_space { uint32_t total_units, free_units, bytes_per_unit; };
#define Q9A_SS_BUFFER_MAX 512U
#define Q9A_SS_BLOCK_REPORT 0x7322U
struct q9_block_report {
    int32_t status;
    uint32_t length;
    char text[Q9A_SS_BUFFER_MAX - 8];
};
#define Q9A_S_INT 3U
#define Q9A_SS_SCFOPT 0x534fU /* Full SCF options on the parameter-block ABI. */
#define Q9A_S_QUIT 2U
#define Q9A_MODE_SIZE 0x2000U
#define Q9A_PERM_DEFAULT 0x113U /* owner rw, group/public read */
#define Q9A_SS_READY 1U
#define Q9A_SS_SIZE 2U
#define Q9A_SS_EOF 6U
#define Q9A_SS_SSIG 26U
#define Q9A_SS_RELEA 27U
#define Q9A_SS_ATTR 0x1cU
/* Q9 extension: rename a closed file within an open directory. */
#define Q9A_SS_RENAME 0x5139U
struct q9a_rename { char old_name[64], new_name[64]; };
/* Set the modification time of an open file or directory. Local time, as the
 * file descriptor report gives it. A file system rounds to its own unit. */
#define Q9A_SS_FILE_TIME 0x7326U
struct q9a_file_time { uint16_t year;uint8_t month, day, hour, minute, second, reserved; };
#define Q9A_SS_PERR 0x7321U /* IOMan print-error request: uint32_t group:number. */
#define Q9A_I_DELETE 0x87
#define Q9A_I_CHDIR 0x86
#define Q9A_MODE_EXEC 4U
#define Q9A_MODE_EXCL 0x10U
#define Q9A_MODE_APPEND 0x20U
#define Q9A_MODE_SHARE 0x40U /* non-sharable/exclusive open */
#define Q9A_I_SEEK 0x88
#define Q9A_I_READ 0x89
#define Q9A_I_WRITE 0x8a
#define Q9A_I_READLN 0x8b
#define Q9A_I_WRITLN 0x8c
#define Q9A_I_GETSTT 0x8d
#define Q9A_I_SETSTT 0x8e
#define Q9A_I_CLOSE 0x8f
#define Q9A_ALIAS 0x90
#define Q9A_RDALST 0x92
#define Q9A_MODE_DIR 0x80U
#define Q9A_SS_FD 0x0fU
#define Q9A_SS_FDINFO 0x20U
struct q9a_fd_info { uint32_t id; unsigned char fd[256]; };
#define Q9A_SS_GPLIST 0x4750U
#define Q9A_SS_MOUSE 0x4d53U
#define Q9A_SS_CANVAS_MOUSE 0x4d43U
#define Q9A_SS_CANVAS_SIZE 0x435aU /* uint32_t, width in low word and height in high word */
#define Q9A_SS_CANVAS_TEXT 0x4d54U /* uint32_t, 1 when native canvas text is supported */
struct q9a_canvas_mouse {
    uint32_t inside, x, y, buttons, sequence, press_x, press_y;
};
#define Q9A_SS_GPGROUP 0x4747U
#define Q9A_GP_PAGE 32 /* entries per GetStt, independent of live buffer count */
struct q9a_gp_info {
    uint16_t key, width, height;
    uint8_t format, loading;
    uint32_t capacity;
};
struct q9a_gp_list {
    uint64_t used;
    uint32_t cursor, count; /* start at zero, repeat until cursor is zero */
    struct q9a_gp_info slots[Q9A_GP_PAGE];
};
struct q9a_mouse_state {
    uint32_t connected, x, y, buttons, wheel, window;
};
#define Q9A_SS_DISPLAY_INFO 0x7326U
struct q9a_display_info { uint32_t width, height, cell_width, cell_height; };
#define Q9A_SS_WSIZE 0x5749U /* columns in low half, rows in high half */
/* GetStt on an open directory, output char[256] including terminator. */
#define Q9A_SS_DIRPATH 0x5144U
#define Q9A_SS_PATHOPT 0U /* native path-option buffer */
#endif
