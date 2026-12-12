/* Q9 ARM64 development process ABI 0xa647. Fixed-width snapshots; SVC #0, x8 service. */
#ifndef Q9A_ABI_H
#define Q9A_ABI_H
#include <stdint.h>
#include <stddef.h>
#include "execution_profile.h"
#include "sound.h"
#define Q9A_ABI_REV Q9A_EXECUTION_ABI
#define Q9A_EXIT 17
#define Q9A_MEMORY 20
#define Q9A_MODULE 21
#define Q9A_PROCESS 23
#define Q9A_YIELD 24
#define Q9A_LINK 32
#define Q9A_LINK_KEEP 0x10000U /* deprecated no-op: all explicit links survive exit */
#define Q9A_LOAD 33
#define Q9A_LOAD_STICKY 0x200U /* retain loaded modules at zero links */
#define Q9A_LOAD_KEEP 0x100U /* deprecated no-op: all explicit loads survive exit */
#define Q9A_UNLINK 36
#define Q9A_UNLOAD 37
#define Q9A_TIME 28
#define Q9A_STIME 29
struct q9a_time { uint32_t seconds, ticks, usecs; };
#define Q9A_SETIME_RTC 1U
/* STime: x0 seconds, x1 edition (1 standard, 2 microseconds), x2 usecs, x3 flags. */
#define Q9A_ID 26
#define Q9A_CHAIN 39
#define Q9A_SPRIOR 51
#define Q9A_SUSER 52
/* Native F_ID output; owner is group in high 16 bits, user in low 16. */
struct q9a_identity {
    uint32_t pid;
    uint16_t priority, age;
    int32_t schedule;
    uint32_t owner;
};
_Static_assert(sizeof(struct q9a_identity)==16, "identity ABI");
#define Q9A_FORK 40
#define Q9A_MAX_PARAMS 4096U
/* Largest extra memory a fork may request: 16 MiB (subject to available loader-supplied RAM). */
#define Q9A_MAX_EXTRA_MEMORY 0x1000000U
struct q9a_fork_request {
    uint64_t mod_name, params;
    uint32_t mem_size, param_size;
    uint16_t priority, path_count, type_lang, orphan;
};
struct q9a_fork_params {
    uint32_t proc_id, owner;
    uint16_t priority, path_count;
    uint32_t param_size, mem_size, reserved;
    uint64_t params, mem_end, mod_head;
};
_Static_assert(sizeof(struct q9a_fork_request)==32, "fork request ABI");
_Static_assert(sizeof(struct q9a_fork_params)==48, "fork startup ABI");
_Static_assert(offsetof(struct q9a_fork_params,params)==24, "fork entry register adapter");
#define Q9A_ICPT 27
#define Q9A_RTE 47
#define Q9A_SEND 48
#define Q9A_SIGMASK 53
#define Q9A_S_WAKE 1U
#define Q9A_S_QUIT 2U
#define Q9A_S_INT 3U
#define Q9A_S_KILL 4U
#define Q9A_S_HANGUP 5U
#define Q9A_APROC 4
#define Q9A_SSPD 59
#define Q9A_GETSYS 41
#define Q9A_SETSYS 81
#define Q9A_SYS_MIN_PRIORITY 0x2aU
#define Q9A_SYS_MAX_AGE 0x2cU
#define Q9A_SRQMEM 55
#define Q9A_SRTMEM 56
#define Q9A_MAX_MEMORY_BLOCKS 64U
#define Q9A_SLEEP 54
#define Q9A_WAIT 66
/* Native F_WAITID: x0 child, x1 signal, x2 wait flag, x3 ticks. */
#define Q9A_WAITID 67
#define Q9A_WT_SIGNAL 1U
#define Q9A_WT_RELEASE 2U
#define Q9A_WAIT_NOHANG 1U
#define Q9A_READ_NOTIFY_CHILD 1U
#define Q9A_READ_CHILD (-2)
/* OS-9 I/O service numbers, native AArch64 registers and negative errors. */
#define Q9A_I_ATTACH 0x80
#define Q9A_I_DETACH 0x81
#define Q9A_ATTACH_LOOKUP 0x100U
#define Q9A_ATTACH_ENSURE 0x200U
#define Q9A_I_DUP 0x82
#define Q9A_I_CREATE 0x83
#define Q9A_I_OPEN 0x84
#define Q9A_I_MAKDIR 0x85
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
#define Q9A_MODE_DIR 0x80U
#define Q9A_SS_FD 0x0fU
#define Q9A_SS_FDINFO 0x20U
struct q9a_fd_info { uint32_t id; unsigned char fd[256]; };
#define Q9A_SS_GPLIST 0x4750U
#define Q9A_SS_MOUSE 0x4d53U
#define Q9A_SS_CANVAS_MOUSE 0x4d43U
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
#define Q9A_SS_WSIZE 0x5749U /* columns in low half, rows in high half */
#define Q9A_SS_PATHOPT 0U /* native path-option buffer */
#define Q9A_WRITE 0xF0
#define Q9A_TICKS 0xF1
#define Q9A_READ 0xF2
#define Q9A_POWER 0xF3
#define Q9A_MEMMAP 0xF4
#define Q9A_MODULE_READ 0xF5
#define Q9A_DIRECTORIES 0xF7
#define Q9A_PATH_REPORT 0xFA
#define Q9A_PATH_NEXT 0U
#define Q9A_PATH_DETAIL 1U
#define Q9A_PATH_LOCAL 2U
/* One record per system path. DETAIL pages through its owners by PID. */
struct q9a_path_info {
    uint32_t system, mode, references, pid, locals;
    char device[33], program[32];
    uint8_t scf, echo, auto_lf, backspace, delete_line, uppercase, page, eor, eof;
    uint8_t reserved[2];
    uint32_t column;
};
_Static_assert(sizeof(struct q9a_path_info)==100, "path report ABI");
#define Q9A_DEVICE 0xF9
/* x0 directory cursor (initially zero), x1 writable record.
 * Return the next cursor, zero at end or a negative OS error. */
struct q9a_device_info {
    char name[33], driver[32], manager[32];
    uint8_t active, selector, reserved;
    uint32_t paths, references, attachments;
};
_Static_assert(sizeof(struct q9a_device_info)==112, "device report ABI");
struct q9a_directories { char data[256], execution[256]; };
#define Q9A_FREE 0
#define Q9A_READY 1
#define Q9A_RUNNING 2
#define Q9A_READING 3
#define Q9A_WAITING 4
#define Q9A_SLEEPING 5
#define Q9A_ZOMBIE 6
#define Q9A_SUSPENDED 7
struct q9a_module_read { uint64_t index, offset, length, buffer; };
struct q9a_segment { uint64_t address, size; };
struct q9a_memory { uint64_t total, free, largest; };
struct q9a_module { uint64_t address, size; uint32_t links, type; uint64_t data_size; uint32_t owner; uint16_t access, attrrev, edition, language; char name[32]; };
struct q9a_process { uint32_t pid, parent, state, status; uint64_t memory, module_address, calls, io_calls, user_ticks, system_ticks, preemptions, age_ticks, last_service, read_bytes, written_bytes; char name[32]; uint32_t owner; uint16_t priority, queue_age; };
#endif
