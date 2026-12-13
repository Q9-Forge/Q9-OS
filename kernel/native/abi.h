/* Native Q9 process ABI. The port supplies the system call register binding. */
#ifndef Q9A_ABI_H
#define Q9A_ABI_H
#include <stdint.h>
#include <stddef.h>
#include "execution_profile.h"
#include "../../include/q9sound.h"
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
#define Q9A_MAX_IO 4096U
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
/* OS-9 I/O service numbers, native registers and negative errors. */
#define Q9A_I_ATTACH 0x80
#define Q9A_I_DETACH 0x81
#define Q9A_ATTACH_LOOKUP 0x100U
#define Q9A_ATTACH_ENSURE 0x200U
#define Q9A_I_DUP 0x82
#define Q9A_I_CREATE 0x83
#define Q9A_I_OPEN 0x84
#define Q9A_I_MAKDIR 0x85
#include "../../include/q9io_abi.h"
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
