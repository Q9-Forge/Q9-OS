//-------------------------------------------------------------------------------------------------
// File:         q9ioman.c
//
// Description:  shared I/O manager: start, service dispatch, paths (open, close, data transfer and
//               status through the file manager), I/O process descriptors (Q$IOFork, Q$IOExit,
//               Q$GIOProc) and the kernel services it uses. Path numbers: a caller in user state
//               sees local numbers 0..31 of its I/O process descriptor, which map to system path
//               numbers 1..Q9IOX_MAX_PATHS-1 of the path table; a caller in system state uses the
//               system path numbers directly. Every file manager call on a path runs with the path
//               lock held; data buffers of user-state callers are checked with Q$ChkMem first.
// Owner:        cla / afoe
// Version:      0.24
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version                                                          | cla
// 26-11-25| 0.11| Named constants instead of numbers (service records, editions, devtype)  | cla
// 26-11-26| 0.12| Kernel lock for the device (Q$CrLk), path lock prepared like a kernel lock| cla
// 26-11-26| 0.13| Relative names, Q$ChgDir, Q$MakDir, Q$Delete, Q$Attach, Q$Detach; device users| cla
// 26-11-26| 0.14| Q$GetDL                                                                  | cla
// 26-11-26| 0.15| Path lock around file manager calls; system path numbers in system state | afoe
// 26-11-26| 0.16| Q$ChkMem of data buffers; Q9_PD_SYSTATE set for each call by its caller | afoe
// 26-11-26| 0.17| Two service tables; Q$TranPN, Q$CIOProc, Q$SGetSt, Q$IODel               | afoe
// 26-11-26| 0.18| Device cur_process: caller from attach until the next detach            | afoe
// 26-11-26| 0.19| Q$Alias, Q$RdAlst; aliases resolved in names (open, chgdir, attach ...)  | afoe
// 26-11-26| 0.20| Q$Config IC_PATHSZ: extended local path table                           | afoe
// 26-11-26| 0.21| Start: console of the init module as paths 0-2, system device as dirs    | afoe
// 26-11-26| 0.22| Q$GetStt SS_DEVNAME answered here                                       | afoe
// 26-11-26| 0.23| Device names end at the first character that is not a name character   | afoe
// 26-11-26| 0.24| Dup entry of the file manager for every further image (pipeman)          | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "../../include/q9errno.h"
#include "q9ioman.h"
#include "../core/paths.h"
#include "q9io_abi.h"
#include "q9k_osproc.h"
#include "q9endian.h"
#include "q9iosvc_32.h"
#include "q9device_info.h"
#include "q9path_info.h"
#include "q9_port_frame.h"
#include "q9k_osglob.h"
#include "q9k_svcnum.h"

#define Q9_MODE_EXEC 0x04U      // access mode bit: execution directory

#define OD_ID       0x04U       // process descriptor: process ID
#define OD_DATA     0x14U       // process descriptor: process data record
#define Q9_SS_DEVTYPE 0x2FU     // status code: type and class of the device (two u16)
#define Q9_SS_DEVNAME 0x0EU     // status code: device name (block: u32 buffer)
#define SS_DEVTYPE_TYPE  0U     // answer of Q9_SS_DEVTYPE: u16 device type
#define SS_DEVTYPE_CLASS 2U     // answer of Q9_SS_DEVTYPE: u16 device class
#define Q9_IO_DUP_EDITION_DUP2 2U   // Q$Dup block edition that carries the wanted path number
#define PDA_IO      0x24U       // process data record: I/O process descriptor
#define IC_PATHSZ   1U          // Q$Config code: size of the local path table
#define IC_SYSDRIVE 0x1CU       // init configuration record: u32 offset of the system device name
#define IC_CONSOLE  0x20U       // init configuration record: u32 offset of the console name
#define MODE_READ   1U          // access mode: read
#define MODE_UPDATE 3U          // access mode: read and write
#define STD_PATHS   3U          // standard paths of the first process (input, output, error)
#define MAX_EXT_PATHS 0xFFFFU   // entries of an extended path table (u16 Q9_IoProc.ext_paths)
#define Q9_FRAME_PRIVILEGE_MASK 3U          // privilege level of a code selector (0 = system state)
#define CHK_READ    1U          // Q$ChkMem mode: the range is read (data to write out)
#define CHK_UPDATE  3U          // Q$ChkMem mode: the range is read and written (data read in)

// ---- small helpers ----------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------------
// Function:     memset
// Description:  Fill memory (the compiler may also call it for structure initialization).
// Parameter:    void *d                          destination
//               int c                            byte value
//               size_t n                         number of bytes
// Return:       void *                           d
//-------------------------------------------------------------------------------------------------
void *memset(void *d, int c, size_t n)
{
    uint8_t *p = d;

    while (n-- > 0U)
        *p++ = (uint8_t)c;
    return d;
}

//-------------------------------------------------------------------------------------------------
// Function:     memcpy
// Description:  Copy memory (the compiler may also call it for structure copies).
// Parameter:    void *d                          destination
//               const void *s                    source
//               size_t n                         number of bytes
// Return:       void *                           d
//-------------------------------------------------------------------------------------------------
void *memcpy(void *d, const void *s, size_t n)
{
    uint8_t *p = d;
    const uint8_t *q = s;

    while (n-- > 0U)
        *p++ = *q++;
    return d;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_strlen
// Description:  Length of a NUL-terminated string.
// Parameter:    const char *s                    string
// Return:       uint32_t                         number of characters before the NUL
//-------------------------------------------------------------------------------------------------
uint32_t q9iox_strlen(const char *s)
{
    uint32_t n = 0U;

    while (s[n] != '\0')
        ++n;
    return n;
}

//-------------------------------------------------------------------------------------------------
// Function:     get32 / put32 / get16 / put16
// Description:  Access to fields of parameter blocks (2-byte packed, little endian).
// Parameter:    const uint8_t *b / uint8_t *b    block
//               uint32_t off                     field offset
//               uint32_t v / uint16_t v          value (put)
// Return:       uint32_t / uint16_t              value (get)
//-------------------------------------------------------------------------------------------------
// ---- kernel services ----------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------------
// Function:     kblock
// Description:  Prepare a kernel parameter block with header and zeroed parameters.
// Parameter:    uint8_t *b                       block of Q9X_PB_MAXSIZE bytes
//               uint16_t code                    service number
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
static void kblock(uint8_t *b, uint16_t code)
{
    memset(b, 0, Q9X_PB_MAXSIZE);
    q9_putle16(b, Q9X_PB_CODE, code);
    q9_putle16(b, Q9X_PB_EDITION, Q9X_SVC_EDITION);
    q9_putle32(b, Q9X_PB_PARAMSIZE, Q9X_PB_MAXSIZE);
}

//-------------------------------------------------------------------------------------------------
// Seal a descriptor clone and publish it with a zero initial link count.
// On success the system allocation remains resident across device detach.
uint32_t q9iox_publish(Q9_ModuleHeader *module)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t address = (uint32_t)(uintptr_t)module;
    kblock(b, Q9_SVC_SETCRC);
    q9_putle32(b, Q9X_SETCRC_HEAD, address);
    uint32_t error = q9iox_kcall(b);
    if (error) return error;
    kblock(b, Q9_SVC_VMODUL);
    q9_putle32(b, Q9X_VMODUL_HEAD, address);
    q9_putle32(b, Q9X_VMODUL_BLOCK, address);
    q9_putle32(b, Q9X_VMODUL_SIZE, module->size);
    return q9iox_kcall(b);
}

//-------------------------------------------------------------------------------------------------
// Function:     alloc_rounded
// Description:  System memory, cleared (Q$SRqMem); the kernel may round the size up.
// Parameter:    uint32_t *size                   in: number of bytes; out: size of the block
// Return:       void *                           memory, or 0 when there is none
//-------------------------------------------------------------------------------------------------
static void *alloc_rounded(uint32_t *size)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    void *p;

    kblock(b, Q9_SVC_SRQMEM);
    q9_putle32(b, Q9X_MEM_SIZE, *size);
    if (q9iox_kcall(b) != Q9_ERR_OK)
        return 0;
    p = (void *)(uintptr_t)q9_getle32(b, Q9X_MEM_PTR);
    *size = q9_getle32(b, Q9X_MEM_SIZE);
    memset(p, 0, *size);
    return p;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_alloc
// Description:  System memory, cleared (Q$SRqMem).
// Parameter:    uint32_t size                    number of bytes
// Return:       void *                           memory, or 0 when there is none
//-------------------------------------------------------------------------------------------------
void *q9iox_alloc(uint32_t size)
{
    return alloc_rounded(&size);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_free
// Description:  Give system memory back (Q$SRtMem).
// Parameter:    void *memory                     memory from q9iox_alloc (0 is ignored)
//               uint32_t size                    its size
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
void q9iox_free(void *memory, uint32_t size)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    if (memory == 0)
        return;
    kblock(b, Q9_SVC_SRTMEM);
    q9_putle32(b, Q9X_MEM_PTR, (uint32_t)(uintptr_t)memory);
    q9_putle32(b, Q9X_MEM_SIZE, size);
    (void)q9iox_kcall(b);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_link
// Description:  Link a module by name (Q$Link).
// Parameter:    const char *name                 module name
//               uint16_t type_lang               wanted type/language, 0 = any
// Return:       Q9_ModuleHeader *                module, or 0 when not found
//-------------------------------------------------------------------------------------------------
Q9_ModuleHeader *q9iox_link(const char *name, uint16_t type_lang)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    kblock(b, Q9_SVC_LINK);
    q9_putle32(b, Q9X_LINK_NAME, (uint32_t)(uintptr_t)name);
    q9_putle16(b, Q9X_LINK_TYLAN, type_lang);
    if (q9iox_kcall(b) != Q9_ERR_OK)
        return 0;
    return (Q9_ModuleHeader *)(uintptr_t)q9_getle32(b, Q9X_LINK_HEAD);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_unlink
// Description:  Unlink a module (Q$Unlink).
// Parameter:    Q9_ModuleHeader *module          module (0 is ignored)
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
void q9iox_unlink(Q9_ModuleHeader *module)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    if (module == 0)
        return;
    kblock(b, Q9_SVC_UNLINK);
    q9_putle32(b, Q9X_UNLINK_HEAD, (uint32_t)(uintptr_t)module);
    (void)q9iox_kcall(b);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_crlk
// Description:  Create a kernel lock (Q$CrLk).
// Parameter:    -
// Return:       Q9_Lock *                        lock, or 0 when the kernel has no memory
//-------------------------------------------------------------------------------------------------
Q9_Lock *q9iox_crlk(void)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    kblock(b, Q9_SVC_CRLK);
    if (q9iox_kcall(b) != Q9_ERR_OK)
        return 0;
    return (Q9_Lock *)(uintptr_t)q9_getle32(b, Q9X_LK_ID);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_dellk
// Description:  Delete a kernel lock (Q$DelLk).
// Parameter:    Q9_Lock *lock                    lock from q9iox_crlk
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
void q9iox_dellk(Q9_Lock *lock)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    kblock(b, Q9_SVC_DELLK);
    q9_putle32(b, Q9X_LK_ID, (uint32_t)(uintptr_t)lock);
    (void)q9iox_kcall(b);
}

//-------------------------------------------------------------------------------------------------
// Function:     fill_records
// Description:  Service records for a list of service numbers: every record points to the common
//               entry. Only system callers may use the original Q$GetPD pointer form.
// Parameter:    uint8_t *records                 first record
//               const uint16_t *codes            service numbers
//               uint32_t n                       number of records
//               int user                         registering user-state calls
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
static void fill_records(uint8_t *records, const uint16_t *codes, uint32_t n, int user)
{
    uint32_t i;

    for (i = 0U; i < n; ++i) {
        uint8_t *r = records + i * Q9IOX_SVC_RECORD;

        q9_putle16(r, Q9X_SVCREC_CODE, codes[i]);
        q9_putle32(r, Q9X_SVCREC_ROUTINE, (uint32_t)(uintptr_t)&q9iox_service_entry);
        q9_putle32(r, Q9X_SVCREC_RESERVED, 0U);
        q9_putle16(r, Q9X_SVCREC_EMIN,
              user && codes[i] == Q9_IO_GETPD ? Q9_IO_GETPD_REPORT : Q9IOX_EDITION_MIN);
        q9_putle16(r, Q9X_SVCREC_EMAX,
              codes[i] == Q9_IO_GETPD ? Q9_IO_GETPD_REPORT :
              codes[i] == Q9_IO_GETDL ? Q9_IO_GETDL_REPORT :
              codes[i] == Q9_IO_DUP ? Q9_IO_DUP_EDITION_DUP2 : Q9IOX_EDITION_MIN);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     register_services
// Description:  Install service records in one dispatch table (Q$SSvc).
// Parameter:    Q9IOX_State *st                  state (data pointer of the routines)
//               uint8_t *records                 first record
//               uint32_t n                       number of records
//               uint16_t flags                   Q9X_SSVC_FLAG_USER or Q9X_SSVC_FLAG_SYSTEM
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t register_services(Q9IOX_State *st, uint8_t *records, uint32_t n, uint16_t flags)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    kblock(b, Q9_SVC_SSVC);
    q9_putle32(b, Q9X_SSVC_COUNT, n);
    q9_putle16(b, Q9X_SSVC_FLAGS, flags);
    q9_putle32(b, Q9X_SSVC_TABLE, (uint32_t)(uintptr_t)records);
    q9_putle32(b, Q9X_SSVC_DATA, (uint32_t)(uintptr_t)st);
    return q9iox_kcall(b);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_initdata
// Description:  Initialize the static storage of a module from its header (Q$InitData).
// Parameter:    Q9_ModuleHeader *module          module
//               void *data                       static storage (without bias)
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
uint32_t q9iox_initdata(Q9_ModuleHeader *module, void *data)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    kblock(b, Q9_SVC_INITDATA);
    q9_putle32(b, Q9X_INITDATA_HEAD, (uint32_t)(uintptr_t)module);
    q9_putle32(b, Q9X_INITDATA_DATA, (uint32_t)(uintptr_t)data);
    return q9iox_kcall(b);
}

//-------------------------------------------------------------------------------------------------
// Function:     lock_acquire
// Description:  Take a kernel lock (Q$AcqLk), sleeping while another process owns it.
// Parameter:    Q9_Lock *lock                    lock (record with its own address as ID)
// Return:       uint32_t                         error number (a signal ends the wait with an
//                                                error, the lock is not taken then)
//-------------------------------------------------------------------------------------------------
static uint32_t lock_acquire(Q9_Lock *lock)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    kblock(b, Q9_SVC_ACQLK);
    q9_putle32(b, Q9X_LK_ID, (uint32_t)(uintptr_t)lock);
    return q9iox_kcall(b);
}

//-------------------------------------------------------------------------------------------------
// Function:     lock_release
// Description:  Give a kernel lock to its first waiter or free it (Q$RelLk).
// Parameter:    Q9_Lock *lock                    lock
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
static void lock_release(Q9_Lock *lock)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    kblock(b, Q9_SVC_RELLK);
    q9_putle32(b, Q9X_LK_ID, (uint32_t)(uintptr_t)lock);
    (void)q9iox_kcall(b);
}

//-------------------------------------------------------------------------------------------------
// Function:     check_memory
// Description:  Ask the kernel whether a process may access a memory range (Q$ChkMem).
// Parameter:    uint8_t *proc                    process descriptor
//               uint32_t addr                    start of the range
//               uint32_t size                    its size
//               uint16_t mode                    CHK_READ or CHK_UPDATE
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t check_memory(uint8_t *proc, uint32_t addr, uint32_t size, uint16_t mode)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    _Static_assert(Q9X_CHKMEM_BLOCK <= Q9X_PB_MAXSIZE, "Q$ChkMem block fits");
    kblock(b, Q9_SVC_CHKMEM);
    q9_putle32(b, Q9X_CHKMEM_SIZE, size);
    q9_putle16(b, Q9X_CHKMEM_MODE, mode);
    q9_putle32(b, Q9X_CHKMEM_ADDR, addr);
    q9_putle32(b, Q9X_CHKMEM_PROC, (uint32_t)(uintptr_t)proc);
    return q9iox_kcall(b);
}

static void report_name(char *out, const Q9_ModuleHeader *module)
{
    if (!module || module->name >= module->size) return;
    const char *name = (const char *)module + module->name;
    for (unsigned i = 0; i < 31 && i < module->size - module->name && name[i]; ++i)
        out[i] = name[i];
}

static uint32_t device_report(Q9IOX_State *st, uint8_t *block, uint8_t *proc, int sys)
{
    if (q9_getle32(block, Q9_PB_PARAM_SIZE) < Q9_IO_GETDL_REPORT_SIZE)
        return Q9_ERR_BPNUM;
    uint32_t addr = q9_getle32(block, Q9_IO_GETDL_BUFFER);
    if (!addr) return Q9_ERR_BPADDR;
    if (!sys) {
        uint32_t error = check_memory(proc, addr, sizeof(struct q9a_device_info), CHK_UPDATE);
        if (error) return error;
    }
    uint32_t cursor = q9_getle32(block, Q9_IO_GETDL_CURSOR);
    Q9_DevList *d = st->devices;
    for (uint32_t i = 0; d && i < cursor; ++i) d = d->next;
    if (d) {
        struct q9a_device_info record = {0};
        record.name[0] = '/';
        report_name(record.name + 1, d->desc_module);
        report_name(record.driver, d->drv_module);
        report_name(record.manager, d->fm_module);
        record.active = 1;
        record.paths = d->use_count;
        if (d->intended_users > d->use_count)
            record.attachments = d->intended_users - d->use_count;
        for (Q9_PathCom *p = d->paths; p; p = p->dev_next)
            record.references += p->open_count;
        for (unsigned i = 0; i < sizeof(record); ++i)
            ((uint8_t *)(uintptr_t)addr)[i] = ((const uint8_t *)&record)[i];
    }
    q9_putle32(block, Q9_IO_GETDL_CURSOR, d ? cursor + 1 : 0);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     find_process
// Description:  Process descriptor of a process ID (Q$FindPD).
// Parameter:    uint32_t id                      process ID
// Return:       uint8_t *                        descriptor, or 0
//-------------------------------------------------------------------------------------------------
static uint8_t *find_process(uint32_t id)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    kblock(b, Q9_SVC_FINDPD);
    q9_putle32(b, Q9X_FINDPD_ID, id);
    if (q9iox_kcall(b) != Q9_ERR_OK)
        return 0;
    return (uint8_t *)(uintptr_t)q9_getle32(b, Q9X_FINDPD_DESC);
}

// ---- I/O process descriptors ------------------------------------------------------------------

//-------------------------------------------------------------------------------------------------
// Function:     iop_slot
// Description:  Address of the I/O process descriptor pointer in the process data record.
// Parameter:    uint8_t *proc                    process descriptor
// Return:       Q9_IoProc **                     slot, or 0 when the process has no data record
//-------------------------------------------------------------------------------------------------
static Q9_IoProc **iop_slot(uint8_t *proc)
{
    uint8_t *data;

    if (proc == 0)
        return 0;
    data = (uint8_t *)(uintptr_t)q9_getle32(proc, OD_DATA);
    if (data == 0)
        return 0;
    return (Q9_IoProc **)(void *)(data + PDA_IO);
}

//-------------------------------------------------------------------------------------------------
// Function:     iop_get
// Description:  I/O process descriptor of a process; created when it does not exist yet (for
//               processes that were running before the I/O manager started).
// Parameter:    uint8_t *proc                    process descriptor
// Return:       Q9_IoProc *                      descriptor, or 0 when there is no memory
//-------------------------------------------------------------------------------------------------
static Q9_IoProc *iop_get(uint8_t *proc)
{
    Q9_IoProc **slot = iop_slot(proc);
    Q9_IoProc *iop;

    if (slot == 0)
        return 0;
    if (*slot != 0)
        return *slot;
    iop = q9iox_alloc(sizeof(Q9_IoProc));
    if (iop == 0)
        return 0;
    iop->sync = Q9_IOPROC_SYNC;
    iop->id = q9_getle32(proc, OD_ID);
    *slot = iop;
    return iop;
}

// ---- paths ------------------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------------
// Function:     from_system
// Description:  Whether a service was called from system state. Callers in system state (system
//               modules, file managers, the kernel itself) use system path numbers directly, as
//               with the existing I/O manager; callers in user state use the local numbers of their
//               I/O process descriptor.
// Parameter:    const void *frame                register frame of the caller (0 = kernel)
// Return:       int                              1 for system state
//-------------------------------------------------------------------------------------------------
static int from_system(const void *frame)
{
    return frame == 0 || (((const Q9X_TrapFrame *)frame)->cs & Q9_FRAME_PRIVILEGE_MASK) == 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     name_length
// Description:  Length of a name element: letters, digits, '_', '.' and '$', as Q$PrsNam takes
//               them. A device name ends at any other character, so "/hc1@" (the whole device)
//               and "/ip0#1" (SPF) name the devices "hc1" and "ip0"; the file manager parses the
//               rest of the full name itself.
// Parameter:    const char *name                 start of the element
// Return:       uint32_t                         number of name characters
//-------------------------------------------------------------------------------------------------
static uint32_t name_length(const char *name)
{
    uint32_t n = 0U;

    while ((name[n] >= 'a' && name[n] <= 'z') || (name[n] >= 'A' && name[n] <= 'Z') ||
           (name[n] >= '0' && name[n] <= '9') || name[n] == '_' || name[n] == '.' ||
           name[n] == '$')
        ++n;
    return n;
}

//-------------------------------------------------------------------------------------------------
static struct q9_paths process_table(Q9_IoProc *iop)
{
    return (struct q9_paths){iop->paths,iop->ext_path_table,Q9_NUM_PATHS,iop->ext_paths};
}

static unsigned local_count(Q9_IoProc *iop)
{
    return q9_path_count(process_table(iop));
}

static Q9_PathId *local_slot(Q9_IoProc *iop, uint32_t local)
{
    return q9_path_slot(process_table(iop),local);
}

// Function:     path_of
// Description:  Path descriptor for a path number of the caller.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *proc                    process descriptor of the caller
//               uint32_t number                  local path number, or the system path number
//                                                for a caller in system state
//               int sys                          1: caller in system state
// Return:       Q9_PathCom *                     descriptor, or 0 for a bad number
//-------------------------------------------------------------------------------------------------
static Q9_PathCom *path_of(Q9IOX_State *st, uint8_t *proc, uint32_t number, int sys)
{
    if (!sys) {
        Q9_IoProc *iop = iop_get(proc);
        if (!iop) return 0;
        number = q9_system_path(process_table(iop),number);
    }
    if (number == 0U || number >= Q9IOX_MAX_PATHS)
        return 0;
    return st->paths[number];
}

//-------------------------------------------------------------------------------------------------
// Enumerate existing process records only. Inspecting a process must not
// allocate its I/O descriptor or change the reference count of any path.
static void report_owner(Q9IOX_State *st, struct q9a_path_info *out, uint32_t after)
{
    const uint8_t *table = (const void *)(uintptr_t)q9_getle32(st->globals, Q9X_OG_PROC_TABLE);
    uint32_t count = table ? q9_getle32(table, 0) : 0;
    for (uint32_t pid = after; pid < count;) {
        ++pid;
        uint8_t *proc = (void *)(uintptr_t)q9_getle32(table, pid * 4);
        Q9_IoProc **slot = iop_slot(proc);
        if (!slot || !*slot) continue;
        const uint8_t *data = (const void *)(uintptr_t)q9_getle32(proc, OD_DATA);
        if (q9_getle32(data, Q9X_PDA_MAIN_ID) != pid) continue; // threads share local slots
        Q9_IoProc *io = *slot;
        for (unsigned j = 0; j < Q9_NUM_PATHS; ++j)
            if (io->paths[j] == out->system) out->locals |= UINT32_C(1) << j;
        out->data_dir = io->data_dir == out->system;
        out->exec_dir = io->exec_dir == out->system;
        if (!out->locals && !out->data_dir && !out->exec_dir) continue;
        out->pid = pid;
        if ((uintptr_t)proc == q9_getle32(st->globals, Q9X_OG_SYS_PROC))
            memcpy(out->program, "kernel", 7);
        else
            report_name(out->program, (const void *)(uintptr_t)q9_getle32(data, Q9X_PDA_MODULE));
        break;
    }
}

static uint32_t path_report(Q9IOX_State *st, uint8_t *block, uint8_t *proc, int sys)
{
    if (q9_getle32(block, Q9_PB_PARAM_SIZE) < Q9_IO_GETPD_REPORT_SIZE) return Q9_ERR_PARAM;
    uint32_t number = q9_getle32(block, Q9_IO_GETPD_PATH);
    uint32_t addr = q9_getle32(block, Q9_IO_GETPD_BUFFER);
    unsigned kind = q9_getle32(block, Q9_IO_GETPD_KIND);
    uint32_t after = q9_getle32(block, Q9_IO_GETPD_AFTER);
    if (!addr || kind > Q9A_PATH_LOCAL || (kind != Q9A_PATH_DETAIL && after)) return Q9_ERR_PARAM;
    struct q9a_path_info info = {0};
    if (!sys) {
        uint32_t error = check_memory(proc, addr, sizeof(info), CHK_UPDATE);
        if (error) return error;
    }
    if (kind == Q9A_PATH_NEXT) {
        if (number >= Q9IOX_MAX_PATHS) return Q9_ERR_PARAM;
        do {
            if (++number == Q9IOX_MAX_PATHS) {
                q9_putle32(block, Q9_IO_GETPD_PATH, 0);
                return Q9_ERR_OK;
            }
        } while (!st->paths[number]);
    }
    Q9_PathCom *pd = path_of(st, proc, number, kind != Q9A_PATH_LOCAL);
    if (!pd) return Q9_ERR_BPNUM;
    info.system = pd->id;
    info.mode = pd->mode & (7U | Q9A_MODE_DIR);
    info.references = pd->open_count;
    info.device[0] = '/';
    report_name(info.device + 1, pd->dev->desc_module);
    if (kind == Q9A_PATH_DETAIL) {
        report_owner(st, &info, after);
        if (!info.pid && after) {
            q9_putle32(block, Q9_IO_GETPD_PATH, 0);
            return Q9_ERR_OK;
        }
        if (pd->type == Q9_DT_SCF && !after) {
            // A reader may be asleep holding the path lock. This internal
            // query copies options without touching its caller state or driver.
            uint8_t query[Q9_IO_GETPD_REPORT_SIZE] = {0};
            q9_putle16(query, Q9_PB_CODE, Q9_IO_GETPD);
            q9_putle16(query, Q9_PB_EDITION, Q9_IO_GETPD_REPORT);
            q9_putle32(query, Q9_PB_PARAM_SIZE, sizeof(query));
            q9_putle32(query, Q9_IO_GETPD_BUFFER, (uintptr_t)&info);
            uint32_t error = q9iox_fm_call(pd->dev, Q9_FM_GETSTAT, query, pd);
            if (error && error != Q9_ERR_UNKSVC) return error;
        }
    }
    memcpy((void *)(uintptr_t)addr, &info, sizeof(info));
    q9_putle32(block, Q9_IO_GETPD_PATH, info.system);
    return Q9_ERR_OK;
}

// Function:     caller_state
// Description:  Record the caller of a file manager call in the path descriptor: its process ID
//               in cur_process and its state in the Q9_PD_SYSTATE bit.
// Parameter:    Q9_PathCom *pd                   path descriptor
//               uint32_t me                      process ID of the caller
//               int sys                          1: caller in system state
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
static void caller_state(Q9_PathCom *pd, uint32_t me, int sys)
{
    pd->cur_process = me;
    if (sys)
        pd->state |= Q9_PD_SYSTATE;
    else
        pd->state &= ~Q9_PD_SYSTATE;
}

//-------------------------------------------------------------------------------------------------
// Function:     path_call
// Description:  Call a file manager entry for a path with the path lock (Q9_PathCom.lock) held, as
//               the existing I/O manager does: another process that uses the same path waits until
//               the entry returns, also when the file manager sleeps inside it (SCF waiting for
//               input). A lock the caller already owns (nested call on the same path) is neither
//               taken nor released again. Q9_PathCom.cur_process names the caller and keeps that
//               value after the call; Q9_PD_SYSTATE in Q9_PathCom.state tells the file manager
//               whether the request comes from system state (SCF checks the buffers of a request
//               from user state itself).
// Parameter:    Q9_PathCom *pd                   path descriptor
//               uint32_t me                      process ID of the caller (0: no locking)
//               int sys                          1: caller in system state
//               uint32_t index                   file manager entry (Q9_FM_*)
//               uint8_t *block                   block passed to the entry
// Return:       uint32_t                         error number of the entry, or of the lock wait
//-------------------------------------------------------------------------------------------------
static uint32_t path_call(Q9_PathCom *pd, uint32_t me, int sys, uint32_t index, uint8_t *block)
{
    int taken = 0;
    uint32_t error;

    if (me != 0U && pd->lock.owner != me) {
        error = lock_acquire(&pd->lock);
        if (error != Q9_ERR_OK)
            return error;
        taken = 1;
    }
    caller_state(pd, me, sys);
    error = q9iox_fm_call(pd->dev, index, block, pd);
    if (taken)
        lock_release(&pd->lock);
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     path_release
// Description:  Remove a path descriptor from the path table and its device, free it and detach
//               the device when this was its last path.
// Parameter:    Q9IOX_State *st                  state
//               Q9_PathCom *pd                   path descriptor
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
static void path_release(Q9IOX_State *st, Q9_PathCom *pd)
{
    Q9_DevList *dev = pd->dev;
    Q9_PathCom **link;

    st->paths[pd->id] = 0;
    for (link = &dev->paths; *link != 0; link = &(*link)->dev_next) {
        if (*link == pd) {
            *link = pd->dev_next;
            break;
        }
    }
    if (dev->use_count > 0U)
        --dev->use_count;
    q9iox_free(pd->name, pd->name_size);
    q9iox_free(pd, dev->pd_size);
    (void)q9iox_detach(st, dev);        // every path holds one user of its device
}

//-------------------------------------------------------------------------------------------------
// Function:     open_named
// Description:  Set up a path descriptor for a name (aliases already resolved) and call one name entry of the file manager
//               with the caller's block. An absolute name ("/dev/...") attaches the device "dev";
//               a relative name uses the device of the default directory of the caller (execution
//               directory with the execution bit in the mode, else data directory) and points
//               Q9_PathCom.dir_path at that directory. Directory changes and ordinary opens
//               use the shared resolver. Special names are parsed by the file manager.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *proc                    process descriptor of the caller
//               const char *name                 path name
//               uint16_t mode                    access mode
//               uint32_t index                   file manager entry (Q9_FM_*)
//               uint8_t *block                   caller's block, passed to the entry
//               int sys_caller                   1: caller in system state
//               Q9_PathCom **out                 receives the descriptor (open on success)
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t open_named(Q9IOX_State *st, uint8_t *proc, const char *name, uint16_t mode,
                           uint32_t index, uint8_t *block, int sys_caller, Q9_PathCom **out)
{
    Q9_IoProc *iop = iop_get(proc);
    Q9_PathCom *dir = 0;
    Q9_DevList *dev;
    Q9_PathCom *pd;
    const char *dev_name;
    uint32_t len, dev_len, sys, error;

    *out = 0;
    if (iop == 0)
        return Q9_ERR_MEMFUL;
    if (name == 0 || name[0] == '\0')
        return Q9_ERR_BPNAM;
    for (sys = 1U; sys < Q9IOX_MAX_PATHS && st->paths[sys] != 0; ++sys)
        ;
    if (sys >= Q9IOX_MAX_PATHS)
        return Q9_ERR_PTHFUL;

    if (name[0] == Q9_PATH_DELIM) {
        dev_name = name + 1;
        dev_len = name_length(dev_name);
    } else {
        uint32_t d = (mode & Q9_MODE_EXEC) != 0U ? iop->exec_dir : iop->data_dir;
        if (d == 0U || d >= Q9IOX_MAX_PATHS || (dir = st->paths[d]) == 0)
            return Q9_ERR_BPNAM;
        dev_name = q9iox_desc_name(dir->dev);
        dev_len = q9iox_strlen(dev_name);
    }
    /* Retain the complete directory name across chd/chx, including a
     * relative chd. Device suffixes (@, #, etc.) belong to their manager.
     * Leave mutation targets intact so a trailing dot never names a parent. */
    char absolute[256];
    if ((index == Q9_FM_CHGDIR || index == Q9_FM_OPEN) &&
        (dir || !dev_name[dev_len] || dev_name[dev_len] == Q9_PATH_DELIM)) {
        const char *base = dir ? (const char *)dir->name : 0;
        if (!q9_resolve(absolute,base,name)) name = absolute;
        else if (dir || dev_len == 0) return Q9_ERR_BPNAM;
    }
    len = q9iox_strlen(name);
    error = q9iox_attach(st, dev_name, dev_len, mode, q9_getle32(proc, OD_ID), &dev);
    if (error != Q9_ERR_OK)
        return error;

    pd = q9iox_alloc(dev->pd_size);
    if (pd == 0) {
        (void)q9iox_detach(st, dev);
        return Q9_ERR_MEMFUL;
    }
    pd->name_size = len + 1U;
    pd->name = q9iox_alloc(pd->name_size);
    if (pd->name == 0) {
        q9iox_free(pd, dev->pd_size);
        (void)q9iox_detach(st, dev);
        return Q9_ERR_MEMFUL;
    }
    memcpy(pd->name, name, pd->name_size);
    pd->name_part = pd->name;            // file managers parse the full name themselves
    pd->id = sys;
    pd->dev = dev;
    pd->dir_path = dir;
    pd->owner.value = q9_getle32(proc, OD_ID) != 0U ? iop->owner.value : 0U;
    pd->mode = mode;
    pd->open_count = 1U;
    pd->type = dev->type;
    pd->dev_class = dev->dev_class;
    q9iox_lock_init(&pd->lock);
    pd->dev_next = dev->paths;
    dev->paths = pd;
    ++dev->use_count;
    st->paths[sys] = pd;

    // File managers walk the paths of the device (dev->paths), so the new path is locked as well.
    error = path_call(pd, q9_getle32(proc, OD_ID), sys_caller, index, block);
    if (error != Q9_ERR_OK) {
        path_release(st, pd);
        return error;
    }
    *out = pd;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     open_pd
// Description:  open_named for a name in which aliases are resolved first.
// Parameter:    as open_named
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t open_pd(Q9IOX_State *st, uint8_t *proc, const char *name, uint16_t mode,
                        uint32_t index, uint8_t *block, int sys_caller, Q9_PathCom **out)
{
    char *resolved = 0;
    uint32_t error;

    *out = 0;
    if (name != 0) {
        error = q9iox_alias_resolve(st, name, &resolved);
        if (error != Q9_ERR_OK)
            return error;
    }
    error = open_named(st, proc, resolved != 0 ? resolved : name, mode, index, block, sys_caller,
                       out);
    if (resolved != 0)
        q9iox_free(resolved, q9iox_strlen(resolved) + 1U);
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_open
// Description:  Q$Open and Q$Create: open a path through the file manager and hand out a local
//               path number; a caller in system state gets the system path number.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   Q$Open or Q$Create block
//               uint8_t *proc                    process descriptor of the caller
//               int create                       1 for Q$Create
//               int sys                          1: caller in system state
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_open(Q9IOX_State *st, uint8_t *block, uint8_t *proc, int create, int sys)
{
    Q9_IoProc *iop = iop_get(proc);
    Q9_PathCom *pd;
    uint32_t local = 0U, error;

    if (iop == 0)
        return Q9_ERR_MEMFUL;
    if (!sys) {
        local = q9_free_path(process_table(iop));
        if (local >= local_count(iop))
            return Q9_ERR_PTHFUL;
    }
    error = open_pd(st, proc, (const char *)(uintptr_t)q9_getle32(block, Q9_IO_OPEN_NAME),
                    q9_getle16(block, Q9_IO_OPEN_MODE), create ? Q9_FM_CREATE : Q9_FM_OPEN, block,
                    sys, &pd);
    if (error != Q9_ERR_OK)
        return error;
    if (sys) {
        q9_putle32(block, Q9_IO_OPEN_PATH, pd->id);
        return Q9_ERR_OK;
    }
    *local_slot(iop, local) = pd->id;
    q9_putle32(block, Q9_IO_OPEN_PATH, local);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_name
// Description:  Q$MakDir and Q$Delete: a path is set up only for the file manager entry and
//               released again whatever the result.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   Q$MakDir or Q$Delete block (name +12, mode +16)
//               uint8_t *proc                    process descriptor of the caller
//               uint32_t index                   Q9_FM_MAKDIR or Q9_FM_DELETE
//               int sys                          1: caller in system state
// Return:       uint32_t                         error number of the file manager
//-------------------------------------------------------------------------------------------------
static uint32_t svc_name(Q9IOX_State *st, uint8_t *block, uint8_t *proc, uint32_t index,
                         int sys)
{
    Q9_PathCom *pd;
    uint32_t error;

    error = open_pd(st, proc, (const char *)(uintptr_t)q9_getle32(block, Q9_IO_MAKDIR_NAME),
                    q9_getle16(block, Q9_IO_MAKDIR_MODE), index, block, sys, &pd);
    if (error == Q9_ERR_OK)
        path_release(st, pd);
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     close_image
// Description:  Close one image of a system path: with the path lock held, lower open_count and
//               call the close entry (the file manager sees every close with the count already
//               lowered and frees its own resources, such as buffers, when it reaches zero); the
//               descriptor is released only then. Nobody else can wait for the lock of a released
//               descriptor: every other user holds an image, so the count stays above zero.
// Parameter:    Q9IOX_State *st                  state
//               Q9_PathCom *pd                   path descriptor
//               uint32_t me                      process ID of the caller
//               int sys                          1: caller in system state
//               uint8_t *block                   block for the file manager (Q$Close layout)
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t close_image(Q9IOX_State *st, Q9_PathCom *pd, uint32_t me, int sys,
                            uint8_t *block)
{
    int taken = 0;
    uint32_t error;

    /* An inherited reader can hold the path lock across a blocking
     * read. Dropping another reference must not wait for its input.
     * These count-only operations do not yield or change caller state. */
    if ((pd->state & Q9_PD_LAST_CLOSE) && pd->open_count > 1U) {
        --pd->open_count;
        return Q9_ERR_OK;
    }
    if (me != 0U && pd->lock.owner != me) {
        error = lock_acquire(&pd->lock);
        if (error != Q9_ERR_OK)
            return error;
        taken = 1;
    }
    if (pd->open_count > 0U)
        --pd->open_count;
    caller_state(pd, me, sys);
    error = q9iox_fm_call(pd->dev, Q9_FM_CLOSE, block, pd);
    if (taken)
        lock_release(&pd->lock);
    if (pd->open_count == 0U)
        path_release(st, pd);
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     close_block
// Description:  Prepare a Q$Close block for a close the I/O manager makes itself.
// Parameter:    uint8_t *block                   block of Q9_IO_CLOSE_SIZE bytes
//               uint32_t path                    path number in the block
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
static void close_block(uint8_t *block, uint32_t path)
{
    memset(block, 0, Q9_IO_CLOSE_SIZE);
    q9_putle16(block, Q9_PB_CODE, Q9_IO_CLOSE);
    q9_putle16(block, Q9_PB_EDITION, Q9X_SVC_EDITION);
    q9_putle32(block, Q9_PB_PARAM_SIZE, Q9_IO_CLOSE_SIZE);
    q9_putle32(block, Q9_IO_CLOSE_PATH, path);
}

//-------------------------------------------------------------------------------------------------
// Function:     dup_image
// Description:  One more image of a path (Q$Dup, a path inherited by a child, the standard paths
//               of the system process): raise open_count, then call the dup entry of the file
//               manager with the path lock held, as the existing I/O manager does. pipeman counts
//               the users of a pipe there (without it, the first close of a child frees a pipe
//               its parent still uses); a file manager without a dup entry needs nothing.
// Parameter:    Q9_PathCom *pd                   path descriptor
//               uint32_t me                      process ID of the caller
//               int sys                          1: caller in system state
// Return:       uint32_t                         error number (the count is restored on error)
//-------------------------------------------------------------------------------------------------
static uint32_t dup_image(Q9_PathCom *pd, uint32_t me, int sys)
{
    uint8_t block[Q9_IO_DUP_SIZE];
    uint32_t error;

    if (pd->open_count == UINT16_MAX) return Q9_ERR_PTHFUL;
    if (pd->state & Q9_PD_LAST_CLOSE) {
        ++pd->open_count;
        return Q9_ERR_OK;
    }
    memset(block, 0, sizeof(block));
    q9_putle16(block, Q9_PB_CODE, Q9_IO_DUP);
    q9_putle16(block, Q9_PB_EDITION, Q9X_SVC_EDITION);
    q9_putle32(block, Q9_PB_PARAM_SIZE, Q9_IO_DUP_SIZE);
    q9_putle32(block, Q9_IO_DUP_PATH, pd->id);
    ++pd->open_count;
    error = path_call(pd, me, sys, Q9_FM_DUP, block);
    if (error == Q9_ERR_UNKSVC)
        error = Q9_ERR_OK;                 // no dup entry
    if (error != Q9_ERR_OK)
        --pd->open_count;
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     system_close
// Description:  Close one image of a system path (default directories).
// Parameter:    Q9IOX_State *st                  state
//               uint32_t sys                     system path number (0 = none)
//               uint32_t me                      process ID of the caller
//               int sys_caller                   1: caller in system state
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
static void system_close(Q9IOX_State *st, uint32_t sys, uint32_t me, int sys_caller)
{
    uint8_t block[Q9_IO_CLOSE_SIZE];
    Q9_PathCom *pd;

    if (sys == 0U || sys >= Q9IOX_MAX_PATHS || (pd = st->paths[sys]) == 0)
        return;
    close_block(block, sys);
    (void)close_image(st, pd, me, sys_caller, block);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_chgdir
// Description:  Q$ChgDir: open a path to the directory through the chgdir entry of the file
//               manager and keep it as the execution directory (execution bit in the mode) or
//               the data directory; the previous one is closed.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   Q$ChgDir block
//               uint8_t *proc                    process descriptor of the caller
//               int sys                          1: caller in system state
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_chgdir(Q9IOX_State *st, uint8_t *block, uint8_t *proc, int sys)
{
    Q9_IoProc *iop = iop_get(proc);
    uint16_t mode = q9_getle16(block, Q9_IO_CHGDIR_MODE);
    Q9_PathCom *pd;
    uint32_t error, old;

    if (iop == 0)
        return Q9_ERR_MEMFUL;
    error = open_pd(st, proc, (const char *)(uintptr_t)q9_getle32(block, Q9_IO_CHGDIR_NAME), mode,
                    Q9_FM_CHGDIR, block, sys, &pd);
    if (error != Q9_ERR_OK)
        return error;
    if ((mode & Q9_MODE_EXEC) != 0U) {
        old = iop->exec_dir;
        iop->exec_dir = pd->id;
    } else {
        old = iop->data_dir;
        iop->data_dir = pd->id;
    }
    system_close(st, old, q9_getle32(proc, OD_ID), sys);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_attach
// Description:  Q$Attach: attach the device named in the block (with or without a leading '/')
//               and return its device table entry.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   Q$Attach block
//               uint8_t *proc                    process descriptor of the caller
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_attach(Q9IOX_State *st, uint8_t *block, uint8_t *proc)
{
    const char *name = (const char *)(uintptr_t)q9_getle32(block, Q9_IO_ATTACH_NAME);
    char *resolved;
    Q9_DevList *dev;
    uint32_t len, error;

    if (name == 0)
        return Q9_ERR_BPNAM;
    error = q9iox_alias_resolve(st, name, &resolved);
    if (error != Q9_ERR_OK)
        return error;
    if (resolved != 0)
        name = resolved;
    if (name[0] == Q9_PATH_DELIM)
        ++name;
    len = name_length(name);
    error = q9iox_hold(st, name, len, q9_getle16(block, Q9_IO_ATTACH_MODE), q9_getle32(proc, OD_ID),
                         &dev);
    if (resolved != 0)
        q9iox_free(resolved, q9iox_strlen(resolved) + 1U);
    if (error == Q9_ERR_OK)
        q9_putle32(block, Q9_IO_ATTACH_DEV, (uint32_t)(uintptr_t)dev);
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_detach
// Description:  Q$Detach: give back one user of a device from Q$Attach.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   Q$Detach block
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_detach(Q9IOX_State *st, uint8_t *block)
{
    Q9_DevList *want = (Q9_DevList *)(uintptr_t)q9_getle32(block, Q9_IO_DETACH_DEV);
    Q9_DevList *d;

    for (d = st->devices; d != 0 && d != want; d = d->next)
        ;
    if (d == 0)
        return Q9_ERR_PARAM;
    if (d->paths != 0 && d->use_count > d->intended_users)
        d->intended_users = d->use_count;
    return q9iox_detach(st, d);
}

//-------------------------------------------------------------------------------------------------
// Function:     close_path
// Description:  Close one local path of a process (one image of its path descriptor).
// Parameter:    Q9IOX_State *st                  state
//               Q9_IoProc *iop                   I/O process descriptor
//               uint32_t local                   local path number
//               uint32_t me                      process ID of the caller
//               int sys_caller                   1: caller in system state
//               uint8_t *block                   block for the file manager (Q$Close layout)
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t close_path(Q9IOX_State *st, Q9_IoProc *iop, uint32_t local, uint32_t me,
                           int sys_caller, uint8_t *block)
{
    Q9_PathId *slot = local_slot(iop, local);
    uint32_t sys = slot != 0 ? *slot : 0U;
    Q9_PathCom *pd;

    if (sys == 0U || sys >= Q9IOX_MAX_PATHS || (pd = st->paths[sys]) == 0)
        return Q9_ERR_BPNUM;
    *slot = 0U;
    return close_image(st, pd, me, sys_caller, block);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_close
// Description:  Q$Close: a local path of the caller, or a system path for a caller in system
//               state.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   Q$Close block
//               uint8_t *proc                    process descriptor of the caller
//               int sys                          1: caller in system state
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_close(Q9IOX_State *st, uint8_t *block, uint8_t *proc, int sys)
{
    uint32_t number = q9_getle32(block, Q9_IO_CLOSE_PATH);
    Q9_IoProc *iop;
    Q9_PathCom *pd;

    if (sys) {
        if ((pd = path_of(st, proc, number, 1)) == 0)
            return Q9_ERR_BPNUM;
        return close_image(st, pd, q9_getle32(proc, OD_ID), 1, block);
    }
    iop = iop_get(proc);
    if (iop == 0)
        return Q9_ERR_BPNUM;
    return close_path(st, iop, number, q9_getle32(proc, OD_ID), 0, block);
}

//-------------------------------------------------------------------------------------------------
// Function:     check_buffers
// Description:  Check the data buffer a user-state caller hands to a read or write entry, as the
//               existing I/O manager does before the call (read: CHK_UPDATE, write: CHK_READ, with
//               the byte count). Status parameters are left to the file manager: with
//               Q9_PD_SYSTATE clear, SCF checks the path option buffer itself.
// Parameter:    uint8_t *block                   parameter block of the caller
//               uint8_t *proc                    process descriptor of the caller
//               uint32_t index                   file manager entry (Q9_FM_*)
// Return:       uint32_t                         error number of Q$ChkMem, or Q9_ERR_OK
//-------------------------------------------------------------------------------------------------
static uint32_t check_buffers(uint8_t *block, uint8_t *proc, uint32_t index)
{
    switch (index) {
    case Q9_FM_READ:
    case Q9_FM_READLN:
        return check_memory(proc, q9_getle32(block, Q9_IO_READ_BUFFER),
                            q9_getle32(block, Q9_IO_READ_COUNT), CHK_UPDATE);
    case Q9_FM_WRITE:
    case Q9_FM_WRITLN:
        return check_memory(proc, q9_getle32(block, Q9_IO_WRITE_BUFFER),
                            q9_getle32(block, Q9_IO_WRITE_COUNT), CHK_READ);
    default:
        return Q9_ERR_OK;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_path_op
// Description:  Services that work on an open path (read, write, lines, seek, status): pass the
//               caller's block and the path descriptor to the file manager entry, with the path
//               lock held; the buffers of a caller in user state are checked first.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   parameter block (path number at Q9_IO_READ_PATH)
//               uint8_t *proc                    process descriptor of the caller
//               uint32_t index                   file manager entry (Q9_FM_*)
//               int sys                          1: caller in system state
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_path_op(Q9IOX_State *st, uint8_t *block, uint8_t *proc, uint32_t index,
                            int sys)
{
    Q9_PathCom *pd = path_of(st, proc, q9_getle32(block, Q9_IO_READ_PATH), sys);
    uint32_t error;

    if (pd == 0)
        return Q9_ERR_BPNUM;
    if (!sys && (error = check_buffers(block, proc, index)) != Q9_ERR_OK)
        return error;
    return path_call(pd, q9_getle32(proc, OD_ID), sys, index, block);
}

//-------------------------------------------------------------------------------------------------
struct retain_context { Q9IOX_State *state; uint32_t caller; int privileged; };

static int retain_path(void *context, uint32_t sys)
{
    struct retain_context *ctx = context;
    if (sys >= Q9IOX_MAX_PATHS || !ctx->state->paths[sys]) return Q9_ERR_BPNUM;
    return dup_image(ctx->state->paths[sys],ctx->caller,ctx->privileged);
}

// Function:     svc_dup
// Description:  Q$Dup: a second local path number for an open path. Edition 1 takes the lowest
//               free number, edition 2 the wanted one (a path open there is closed first). A
//               caller in system state gets the same system path number with one more image.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   Q$Dup block
//               uint8_t *proc                    process descriptor of the caller
//               int sys                          1: caller in system state
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_dup(Q9IOX_State *st, uint8_t *block, uint8_t *proc, int sys)
{
    Q9_IoProc *iop = iop_get(proc);
    Q9_PathCom *pd = path_of(st, proc, q9_getle32(block, Q9_IO_DUP_PATH), sys);
    uint32_t local;

    if (iop == 0)
        return Q9_ERR_MEMFUL;
    if (pd == 0)
        return Q9_ERR_BPNUM;
    if (sys) {
        uint32_t error = dup_image(pd, q9_getle32(proc, OD_ID), 1);

        if (error == Q9_ERR_OK)
            q9_putle32(block, Q9_IO_DUP_NEW_PATH, pd->id);
        return error;
    }
    if (q9_getle16(block, Q9_PB_EDITION) >= Q9_IO_DUP_EDITION_DUP2) {
        local = q9_getle32(block, Q9_IO_DUP_DUP2_PATH);
        if (local_slot(iop, local) == 0)
            return Q9_ERR_BPNUM;
        if (*local_slot(iop, local) == pd->id)
            return Q9_ERR_OK;              // already that path
        if (*local_slot(iop, local) != 0U) {
            uint8_t cb[Q9_IO_CLOSE_SIZE];

            close_block(cb, local);
            (void)close_path(st, iop, local, q9_getle32(proc, OD_ID), 0, cb);
        }
    } else {
        local = q9_free_path(process_table(iop));
        if (local >= local_count(iop))
            return Q9_ERR_PTHFUL;
    }
    struct retain_context ctx = {st,q9_getle32(proc, OD_ID),0};
    int error = q9_retain_slot(process_table(iop),local,pd->id,&ctx,retain_path);
    if (error) return error;
    q9_putle32(block, Q9_IO_DUP_NEW_PATH, local);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     getstat
// Description:  Q$GetStt and Q$SGetSt on a path descriptor: status codes that belong to every
//               device are answered here, all others go to the file manager. SS_DEVTYPE: the
//               parameter points to two u16, device type and class. SS_DEVNAME: the parameter
//               points to a block whose first u32 is the buffer; it receives the name of the
//               device descriptor without '/' and with its NUL (the existing I/O manager checks
//               the length of the name with Q$ChkMem for a caller in user state).
// Parameter:    Q9_PathCom *pd                   path descriptor (0 = bad path number)
//               uint8_t *block                   Q$GetStt block
//               uint8_t *proc                    process descriptor of the caller
//               int sys                          1: caller in system state
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t getstat(Q9_PathCom *pd, uint8_t *block, uint8_t *proc, int sys)
{
    uint8_t *param = (uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_GETSTAT_PARAM);
    uint16_t code = q9_getle16(block, Q9_IO_GETSTAT_CODE);

    if (pd == 0)
        return Q9_ERR_BPNUM;
    if (code == Q9_SS_DEVTYPE) {
        if (param == 0)
            return Q9_ERR_PARAM;
        q9_putle16(param, SS_DEVTYPE_TYPE, pd->type);
        q9_putle16(param, SS_DEVTYPE_CLASS, pd->dev_class);
        return Q9_ERR_OK;
    }
    if (code == Q9A_SS_DIRPATH) {
        if (!param || !(pd->mode & Q9A_MODE_DIR) || !pd->name ||
            pd->name[0] != '/' || !pd->name_size || pd->name_size > 256U)
            return Q9_ERR_PARAM;
        if (!sys) {
            uint32_t error = check_memory(proc, (uintptr_t)param, pd->name_size, CHK_UPDATE);
            if (error != Q9_ERR_OK) return error;
        }
        memcpy(param, pd->name, pd->name_size);
        return Q9_ERR_OK;
    }
    if (code == Q9_SS_DEVNAME) {
        const char *name = q9iox_desc_name(pd->dev);
        uint32_t len = q9iox_strlen(name);
        uint32_t buffer, error;

        if (param == 0 || (buffer = q9_getle32(param, 0U)) == 0U)
            return Q9_ERR_PARAM;
        if (!sys && (error = check_memory(proc, buffer, len, CHK_UPDATE)) != Q9_ERR_OK)
            return error;
        memcpy((void *)(uintptr_t)buffer, name, len + 1U);
        return Q9_ERR_OK;
    }
    return path_call(pd, q9_getle32(proc, OD_ID), sys, Q9_FM_GETSTAT, block);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_tranpn
// Description:  Q$TranPN (system state): the system path number of a local path of a process.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   Q$TranPN block
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_tranpn(Q9IOX_State *st, uint8_t *block)
{
    uint8_t *p = find_process(q9_getle32(block, Q9_IO_TRANPN_PROC));
    uint32_t local = q9_getle32(block, Q9_IO_TRANPN_USER_PATH);
    Q9_IoProc *iop;
    Q9_PathId *slot;

    if (p == 0)
        return Q9_ERR_IPRCID;
    iop = iop_get(p);
    slot = iop != 0 ? local_slot(iop, local) : 0;
    if (slot == 0 || *slot == 0U || *slot >= Q9IOX_MAX_PATHS || st->paths[*slot] == 0)
        return Q9_ERR_BPNUM;
    q9_putle32(block, Q9_IO_TRANPN_SYS_PATH, *slot);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_cioproc
// Description:  Q$CIOProc (user state): copy the I/O process descriptor of a process into the
//               caller's buffer, at most the bytes wanted. Process ID 0 is not the caller here
//               (the existing I/O manager answers it with QErr$IPrcID).
// Parameter:    uint8_t *block                   Q$CIOProc block
//               uint8_t *proc                    process descriptor of the caller
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_cioproc(uint8_t *block, uint8_t *proc)
{
    uint8_t *p = find_process(q9_getle32(block, Q9_IO_CIOPROC_PROC));
    uint32_t buffer = q9_getle32(block, Q9_IO_CIOPROC_BUFFER);
    uint32_t count = q9_getle32(block, Q9_IO_CIOPROC_COUNT);
    Q9_IoProc *iop;
    uint32_t error;

    if (p == 0)
        return Q9_ERR_IPRCID;
    iop = iop_get(p);
    if (iop == 0)
        return Q9_ERR_MEMFUL;
    if (count > sizeof(Q9_IoProc))
        count = sizeof(Q9_IoProc);
    if (buffer == 0U)
        return Q9_ERR_PARAM;
    error = check_memory(proc, buffer, count, CHK_UPDATE);
    if (error != Q9_ERR_OK)
        return error;
    memcpy((void *)(uintptr_t)buffer, iop, count);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_iodel
// Description:  Q$IODel (system state): an I/O module may not go while a device uses it as file
//               manager, driver or descriptor.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   Q$IODel block
// Return:       uint32_t                         Q9_ERR_MODBSY when a device uses the module
//-------------------------------------------------------------------------------------------------
static uint32_t svc_iodel(Q9IOX_State *st, uint8_t *block)
{
    Q9_ModuleHeader *m = (Q9_ModuleHeader *)(uintptr_t)q9_getle32(block, Q9_IO_IODEL_MODULE);
    Q9_DevList *d;

    for (d = st->devices; d != 0; d = d->next) {
        if (d->fm_module == m || d->drv_module == m || d->desc_module == m)
            return Q9_ERR_MODBSY;
    }
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_rdalst
// Description:  Q$RdAlst: the alias list into the caller's buffer (checked with Q$ChkMem for a
//               caller in user state, as the existing I/O manager does).
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   Q$RdAlst block
//               uint8_t *proc                    process descriptor of the caller
//               int sys                          1: caller in system state
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_rdalst(Q9IOX_State *st, uint8_t *block, uint8_t *proc, int sys)
{
    uint32_t buffer = q9_getle32(block, Q9_IO_RDALST_BUFFER);
    uint32_t count = q9_getle32(block, Q9_IO_RDALST_COUNT);
    uint32_t error;

    if (buffer == 0U)
        return Q9_ERR_PARAM;
    if (!sys && (error = check_memory(proc, buffer, count, CHK_UPDATE)) != Q9_ERR_OK)
        return error;
    q9iox_alias_read(st, (uint8_t *)(uintptr_t)buffer, &count);
    q9_putle32(block, Q9_IO_RDALST_COUNT, count);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_config
// Description:  Q$Config with its only code IC_PATHSZ: the parameter points to the number of
//               local paths wanted beyond the first 32. The extended path table grows to that
//               size (as the kernel rounds the memory up; the entries are copied), the same size
//               is accepted without change, a smaller one is refused; other codes are unknown.
// Parameter:    uint8_t *block                   Q$Config block
//               uint8_t *proc                    process descriptor of the caller
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_config(uint8_t *block, uint8_t *proc)
{
    const uint8_t *param = (const uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_CONFIG_PARAM);
    Q9_IoProc *iop = iop_get(proc);
    Q9_PathId *table;
    uint32_t wanted, size;

    if (q9_getle32(block, Q9_IO_CONFIG_CODE) != IC_PATHSZ)
        return Q9_ERR_UNKSVC;
    if (iop == 0)
        return Q9_ERR_MEMFUL;
    if (param == 0)
        return Q9_ERR_PARAM;
    wanted = q9_getle32(param, 0U);
    if (iop->ext_path_table != 0 && wanted <= iop->ext_paths)
        return wanted < iop->ext_paths ? Q9_ERR_PARAM : Q9_ERR_OK;
    if (wanted == 0U)
        return Q9_ERR_OK;
    if (wanted > MAX_EXT_PATHS)
        return Q9_ERR_PARAM;
    size = wanted * (uint32_t)sizeof(Q9_PathId);
    table = alloc_rounded(&size);
    if (table == 0)
        return Q9_ERR_MEMFUL;
    if (iop->ext_path_table != 0) {
        memcpy(table, iop->ext_path_table, (uint32_t)iop->ext_paths * sizeof(Q9_PathId));
        q9iox_free(iop->ext_path_table, (uint32_t)iop->ext_paths * sizeof(Q9_PathId));
    }
    iop->ext_path_table = table;
    iop->ext_paths = (uint16_t)(size / sizeof(Q9_PathId));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_iofork
// Description:  Q$IOFork: give a new process its I/O process descriptor and let it inherit the
//               first paths of its parent and its default directories (each a further image,
//               dup_image).
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   Q$IOFork block
//               uint8_t *proc                    process descriptor of the caller
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_iofork(Q9IOX_State *st, uint8_t *block, uint8_t *proc)
{
    uint8_t *child = find_process(q9_getle32(block, Q9_IO_IOFORK_CHILD));
    uint8_t *parent = find_process(q9_getle32(block, Q9_IO_IOFORK_PARENT));
    uint32_t count = q9_getle32(block, Q9_IO_IOFORK_PATHS);
    uint32_t me = q9_getle32(proc, OD_ID);
    Q9_IoProc *iop, *piop;
    struct retain_context fork = {st,me,1};


    if (child == 0)
        return Q9_ERR_OK;                  // nothing to set up
    iop = iop_get(child);
    if (iop == 0)
        return Q9_ERR_MEMFUL;
    piop = parent != 0 ? *iop_slot(parent) : 0;
    if (piop == 0)
        return Q9_ERR_OK;
    iop->owner = piop->owner;
    q9_inherit_paths(process_table(iop),process_table(piop),count,&fork,retain_path);
    // The default directories are inherited as further images of the parent's paths.
    if (piop->exec_dir != 0U && st->paths[piop->exec_dir] != 0 &&
        dup_image(st->paths[piop->exec_dir], me, 1) == Q9_ERR_OK)
        iop->exec_dir = piop->exec_dir;
    if (piop->data_dir != 0U && st->paths[piop->data_dir] != 0 &&
        dup_image(st->paths[piop->data_dir], me, 1) == Q9_ERR_OK)
        iop->data_dir = piop->data_dir;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_ioexit
// Description:  Q$IOExit: close the paths of an ending process and release its I/O process
//               descriptor; with Q9_IOEXIT_KEEP_PATHS (Q$Chain) everything stays. A process that
//               is ended while it sleeps inside a file manager call still owns that path lock; it
//               is handed on first, else closing the path would wait for it forever.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   Q$IOExit block
//               uint8_t *proc                    process descriptor of the caller (the ending
//                                                process itself, or the one that ends it)
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t svc_ioexit(Q9IOX_State *st, uint8_t *block, uint8_t *proc)
{
    uint32_t id = q9_getle32(block, Q9_IO_IOEXIT_PROC);
    Q9_IoProc **slot = iop_slot(find_process(id));
    uint32_t me = q9_getle32(proc, OD_ID);
    uint8_t cb[Q9_IO_CLOSE_SIZE];
    uint32_t i;

    if ((q9_getle32(block, Q9_IO_IOEXIT_PATHS) & Q9_IOEXIT_KEEP_PATHS) != 0U)
        return Q9_ERR_OK;
    for (i = 1U; i < Q9IOX_MAX_PATHS; ++i) {
        if (id != 0U && st->paths[i] != 0 && st->paths[i]->lock.owner == id)
            lock_release(&st->paths[i]->lock);
    }
    if (slot == 0 || *slot == 0)
        return Q9_ERR_OK;
    for (i = 0U; i < local_count(*slot); ++i) {
        if (*local_slot(*slot, i) == 0U)
            continue;
        close_block(cb, i);
        (void)close_path(st, *slot, i, me, 1, cb);
    }
    system_close(st, (*slot)->exec_dir, me, 1);
    system_close(st, (*slot)->data_dir, me, 1);
    q9iox_free((*slot)->ext_path_table, (uint32_t)(*slot)->ext_paths * sizeof(Q9_PathId));
    q9iox_free(*slot, sizeof(Q9_IoProc));
    *slot = 0;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_service
// Description:  Dispatch one I/O service on the service number in the block.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *block                   parameter block
//               uint8_t *proc                    process descriptor of the caller
//               void *frame                      register frame of the caller (its code selector
//                                                tells user from system state)
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
uint32_t q9iox_service(Q9IOX_State *st, uint8_t *block, uint8_t *proc, void *frame)
{
    int sys = from_system(frame);

    switch (q9_getle16(block, Q9_PB_CODE)) {
    case Q9_IO_OPEN:
        return svc_open(st, block, proc, 0, sys);
    case Q9_IO_CREATE:
        return svc_open(st, block, proc, 1, sys);
    case Q9_IO_CLOSE:
        return svc_close(st, block, proc, sys);
    case Q9_IO_READ:
        return svc_path_op(st, block, proc, Q9_FM_READ, sys);
    case Q9_IO_READLN:
        return svc_path_op(st, block, proc, Q9_FM_READLN, sys);
    case Q9_IO_WRITE:
        return svc_path_op(st, block, proc, Q9_FM_WRITE, sys);
    case Q9_IO_WRITLN:
        return svc_path_op(st, block, proc, Q9_FM_WRITLN, sys);
    case Q9_IO_SEEK:
        return svc_path_op(st, block, proc, Q9_FM_SEEK, sys);
    case Q9_IO_DUP:
        return svc_dup(st, block, proc, sys);
    case Q9_IO_GETSTAT:
        return getstat(path_of(st, proc, q9_getle32(block, Q9_IO_GETSTAT_PATH), sys), block, proc,
                       sys);
    case Q9_IO_SGETSTAT:
        // a system path number, also from user state
        return getstat(path_of(st, proc, q9_getle32(block, Q9_IO_GETSTAT_PATH), 1), block, proc,
                       sys);
    case Q9_IO_TRANPN:
        return svc_tranpn(st, block);
    case Q9_IO_CIOPROC:
        return svc_cioproc(block, proc);
    case Q9_IO_IODEL:
        return svc_iodel(st, block);
    case Q9_IO_ALIAS: {
        const char *source=(const char *)(uintptr_t)q9_getle32(block,Q9_IO_ALIAS_ALIAS_NAME);
        const char *target=(const char *)(uintptr_t)q9_getle32(block,Q9_IO_ALIAS_REAL_NAME);
        if(!sys) {
            const uint8_t *data=(const uint8_t *)(uintptr_t)q9_getle32(proc,OD_DATA);
            if(!data || q9_getle32(data,Q9X_PDA_USER)) return Q9_ERR_PERMIT;
            for(unsigned i=0;i<2;++i) {
                const char *p=i?target:source;
                if(!p) continue;
                unsigned limit=i?256:33;
                for(unsigned j=0;;++j) {
                    if(j==limit) return Q9_ERR_BPNAM;
                    unsigned rc=check_memory(proc,(uintptr_t)p+j,1,CHK_READ);
                    if(rc) return rc;
                    if(!p[j]) break;
                }
            }
        }
        return q9iox_alias_define(st,source,target);
    }
    case Q9_IO_RDALST:
        return svc_rdalst(st, block, proc, sys);
    case Q9_IO_CONFIG:
        return svc_config(block, proc);
    case Q9_IO_SETSTAT:
        return svc_path_op(st, block, proc, Q9_FM_SETSTAT, sys);
    case Q9_IO_CHGDIR:
        return svc_chgdir(st, block, proc, sys);
    case Q9_IO_MAKDIR:
        return svc_name(st, block, proc, Q9_FM_MAKDIR, sys);
    case Q9_IO_DELETE:
        return svc_name(st, block, proc, Q9_FM_DELETE, sys);
    case Q9_IO_ATTACH:
        return svc_attach(st, block, proc);
    case Q9_IO_DETACH:
        return svc_detach(st, block);
    case Q9_IO_IOFORK:
        return svc_iofork(st, block, proc);
    case Q9_IO_IOEXIT:
        return svc_ioexit(st, block, proc);
    case Q9_IO_GIOPROC: {
        uint32_t id = q9_getle32(block, Q9_IO_GIOPROC_PROC);
        uint8_t *p = id == 0U ? proc : find_process(id);   // 0 = the caller
        Q9_IoProc **slot = iop_slot(p);
        if (slot == 0 || *slot == 0)
            return Q9_ERR_BPNUM;
        q9_putle32(block, Q9_IO_GIOPROC_IOP, (uint32_t)(uintptr_t)*slot);
        return Q9_ERR_OK;
    }
    case Q9_IO_GETDL:
        if (q9_getle16(block, Q9_PB_EDITION) == Q9_IO_GETDL_REPORT)
            return device_report(st, block, proc, sys);
        // the device list: first entry, the others through Q9_DevList.next
        q9_putle32(block, Q9_IO_GETDL_DEV, (uint32_t)(uintptr_t)st->devices);
        return Q9_ERR_OK;
    case Q9_IO_GETPD: {
        if (q9_getle16(block, Q9_PB_EDITION) == Q9_IO_GETPD_REPORT)
            return path_report(st, block, proc, sys);
        if (!sys) return Q9_ERR_PERMIT;
        uint32_t number = q9_getle32(block, Q9_IO_GETPD_PATH);
        if (number == 0U || number >= Q9IOX_MAX_PATHS || st->paths[number] == 0)
            return Q9_ERR_BPNUM;
        q9_putle32(block, Q9_IO_GETPD_PD, (uint32_t)(uintptr_t)st->paths[number]);
        return Q9_ERR_OK;
    }
    default:
        return Q9_ERR_UNKSVC;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     init_string
// Description:  A name from the configuration record of the init module.
// Parameter:    const uint8_t *init              init module (its exec field points to the record)
//               uint32_t field                   IC_CONSOLE or IC_SYSDRIVE
// Return:       const char *                     name, or 0 when the field is empty
//-------------------------------------------------------------------------------------------------
static const char *init_string(const uint8_t *init, uint32_t field)
{
    const uint8_t *record = init + ((const Q9_ModuleHeader *)(const void *)init)->exec;
    uint32_t offset = q9_getle32(record, field);

    if (offset == 0U || init[offset] == '\0')
        return 0;
    return (const char *)(init + offset);
}

//-------------------------------------------------------------------------------------------------
// Function:     startup_paths
// Description:  As the existing I/O manager does when it starts: open the console of the init
//               module for the system process as its paths 0, 1 and 2 (one path, three images)
//               and make the system device its data and execution directory. Processes forked by
//               it, the first process among them, inherit both through Q$IOFork. A console or
//               device that cannot be opened is left out.
// Parameter:    Q9IOX_State *st                  state
//               uint8_t *globals                 system globals
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
static void startup_paths(Q9IOX_State *st, uint8_t *globals)
{
    const uint8_t *init = (const uint8_t *)(uintptr_t)q9_getle32(globals, Q9X_OG_INIT_MODULE);
    uint8_t *proc = (uint8_t *)(uintptr_t)q9_getle32(globals, Q9X_OG_CUR_PROC);
    uint8_t block[Q9X_PB_MAXSIZE];
    Q9_IoProc *iop;
    Q9_PathCom *pd;
    const char *name;
    uint32_t i;

    if (init == 0 || proc == 0 || (iop = iop_get(proc)) == 0)
        return;
    name = init_string(init, IC_CONSOLE);
    if (name != 0) {
        memset(block, 0, sizeof(block));
        q9_putle16(block, Q9_PB_CODE, Q9_IO_OPEN);
        q9_putle16(block, Q9_PB_EDITION, Q9X_SVC_EDITION);
        q9_putle32(block, Q9_PB_PARAM_SIZE, Q9_IO_OPEN_SIZE);
        q9_putle32(block, Q9_IO_OPEN_NAME, (uint32_t)(uintptr_t)name);
        q9_putle16(block, Q9_IO_OPEN_MODE, MODE_UPDATE);
        if (open_pd(st, proc, name, MODE_UPDATE, Q9_FM_OPEN, block, 1, &pd) == Q9_ERR_OK) {
            iop->paths[0] = pd->id;
            for (i = 1U; i < STD_PATHS; ++i) {
                if (dup_image(pd, q9_getle32(proc, OD_ID), 1) == Q9_ERR_OK)
                    iop->paths[i] = pd->id;
            }
        }
    }
    name = init_string(init, IC_SYSDRIVE);
    if (name != 0) {
        uint16_t modes[2] = { MODE_READ, MODE_READ | Q9_MODE_EXEC };

        for (i = 0U; i < 2U; ++i) {
            memset(block, 0, sizeof(block));
            q9_putle16(block, Q9_PB_CODE, Q9_IO_CHGDIR);
            q9_putle16(block, Q9_PB_EDITION, Q9X_SVC_EDITION);
            q9_putle32(block, Q9_PB_PARAM_SIZE, Q9_IO_CHGDIR_SIZE);
            q9_putle32(block, Q9_IO_CHGDIR_NAME, (uint32_t)(uintptr_t)name);
            q9_putle16(block, Q9_IO_CHGDIR_MODE, modes[i]);
            (void)svc_chgdir(st, block, proc, 1);
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_init
// Description:  Start of the I/O manager: clear the state and register the I/O services with
//               Q$SSvc in two tables, as the existing I/O manager does: the path services in both,
//               Q$GetPD reports in both, Q$CIOProc only for user state, Q$IOFork, Q$IOExit, Q$GIOProc, Q$TranPN
//               and Q$IODel only for system state, Q$SGetSt, Q$GetDL, Q$Alias, Q$RdAlst and Q$Config
//               in both. Then the console and the system device of the init module are opened for
//               the system process (startup_paths).
// Parameter:    Q9IOX_State *st                  static storage of the module
//               uint8_t *globals                 system globals
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
uint32_t q9iox_init(Q9IOX_State *st, uint8_t *globals)
{
    // Path services: in both tables (in system state with system path numbers).
    static const uint16_t path_codes[] = {
        Q9_IO_ATTACH, Q9_IO_CHGDIR, Q9_IO_CLOSE, Q9_IO_CREATE, Q9_IO_DELETE, Q9_IO_DETACH,
        Q9_IO_DUP, Q9_IO_GETSTAT, Q9_IO_MAKDIR, Q9_IO_OPEN, Q9_IO_READ, Q9_IO_READLN,
        Q9_IO_SEEK, Q9_IO_SETSTAT, Q9_IO_WRITE, Q9_IO_WRITLN
    };
    // Further services, as the existing I/O manager registers them.
    static const uint16_t user_codes[] = {
        Q9_IO_GETPD,
        Q9_IO_CIOPROC, Q9_IO_SGETSTAT, Q9_IO_GETDL, Q9_IO_ALIAS, Q9_IO_RDALST, Q9_IO_CONFIG
    };
    static const uint16_t system_codes[] = {
        Q9_IO_GETPD, Q9_IO_IOFORK, Q9_IO_IOEXIT, Q9_IO_GIOPROC, Q9_IO_TRANPN, Q9_IO_IODEL,
        Q9_IO_SGETSTAT, Q9_IO_GETDL, Q9_IO_ALIAS, Q9_IO_RDALST, Q9_IO_CONFIG
    };
    uint32_t n_path = sizeof(path_codes) / sizeof(path_codes[0]);
    uint32_t n_user = n_path + sizeof(user_codes) / sizeof(user_codes[0]);
    uint32_t n_system = n_path + sizeof(system_codes) / sizeof(system_codes[0]);
    uint8_t *user_table, *system_table;
    uint32_t error;

    _Static_assert(sizeof(Q9IOX_State) <= Q9IOX_STATE_SIZE, "state fits the static storage");
    _Static_assert(2U * sizeof(path_codes) / sizeof(path_codes[0]) +
                   sizeof(user_codes) / sizeof(user_codes[0]) +
                   sizeof(system_codes) / sizeof(system_codes[0]) <= Q9IOX_MAX_SERVICES,
                   "service records");
    _Static_assert(Q9IOX_SVC_RECORD == Q9X_SVCREC_SIZE, "service record size");
    memset(st, 0, sizeof(*st));
    st->globals = globals;
    user_table = st->records;
    system_table = st->records + n_user * Q9IOX_SVC_RECORD;
    fill_records(user_table, path_codes, n_path, 1);
    fill_records(user_table + n_path * Q9IOX_SVC_RECORD, user_codes, n_user - n_path, 1);
    fill_records(system_table, path_codes, n_path, 0);
    fill_records(system_table + n_path * Q9IOX_SVC_RECORD, system_codes, n_system - n_path, 0);
    error = register_services(st, user_table, n_user, Q9X_SSVC_FLAG_USER);
    if (error == Q9_ERR_OK)
        error = register_services(st, system_table, n_system, Q9X_SSVC_FLAG_SYSTEM);
    if (error == Q9_ERR_OK)
        startup_paths(st, globals);
    return error;
}
